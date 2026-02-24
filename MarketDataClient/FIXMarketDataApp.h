#pragma once

#include <quickfix/Application.h>
#include <quickfix/MessageCracker.h>
#include <quickfix/Values.h>
#include <quickfix/Session.h>
#include <quickfix/fix44/MarketDataSnapshotFullRefresh.h>
#include <quickfix/fix44/MarketDataIncrementalRefresh.h>
#include <quickfix/fix44/MarketDataRequest.h>

#include "OHLCBarAggregator.h"
#include <iostream>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <chrono>

struct WSMessage {
    std::string symbol;
    double bid;
    double ask;
    long long timestamp;
};

class FIXMarketDataApp : public FIX::Application, public FIX::MessageCracker {
public:
    FIXMarketDataApp(OHLCBarAggregator& ohlc) : m_ohlc(ohlc) {
        m_lastStatusUpdate = std::chrono::system_clock::now();
    }

    void onCreate(const FIX::SessionID& sessionID) override {
        std::cout << "Session created: " << sessionID << std::endl;
    }

    void onLogon(const FIX::SessionID& sessionID) override {
        std::cout << "Logon: " << sessionID << std::endl;
        subscribe(sessionID, "EURUSD");
        subscribe(sessionID, "GBPUSD");
        subscribe(sessionID, "USDJPY");
    }

    void onLogout(const FIX::SessionID& sessionID) override {
        std::cout << "Logout: " << sessionID << std::endl;
    }

    void toAdmin(FIX::Message&, const FIX::SessionID&) override {}
    void toApp(FIX::Message&, const FIX::SessionID&) override {}
    void fromAdmin(const FIX::Message&, const FIX::SessionID&) override {}
    void fromApp(const FIX::Message& message, const FIX::SessionID& sessionID) override {
        crack(message, sessionID);
        checkStatusUpdate();
    }

    void onMessage(const FIX44::MarketDataSnapshotFullRefresh& message, const FIX::SessionID&) override {
        FIX::Symbol symbol;
        message.get(symbol);

        FIX::NoMDEntries noMDEntries;
        message.get(noMDEntries);

        FIX44::MarketDataSnapshotFullRefresh::NoMDEntries group;
        double bid = 0, ask = 0, last = 0;

        for (int i = 1; i <= noMDEntries; ++i) {
            message.getGroup(i, group);
            FIX::MDEntryType type;
            FIX::MDEntryPx px;
            group.get(type);
            group.get(px);

            if (type == FIX::MDEntryType_BID) bid = px;
            else if (type == FIX::MDEntryType_OFFER) ask = px;
            else if (type == FIX::MDEntryType_TRADE) {
                last = px;
                m_ohlc.onPrice(symbol.getString(), px, 0); // Snapshot usually doesn't have size for last trade here
            }
        }

        if (bid > 0 && ask > 0) {
            pushWSUpdate(symbol.getString(), bid, ask);
        }
    }

    void onMessage(const FIX44::MarketDataIncrementalRefresh& message, const FIX::SessionID&) override {
        FIX::NoMDEntries noMDEntries;
        message.get(noMDEntries);

        FIX44::MarketDataIncrementalRefresh::NoMDEntries group;
        for (int i = 1; i <= noMDEntries; ++i) {
            message.getGroup(i, group);
            FIX::MDEntryType type;
            FIX::Symbol symbol;
            FIX::MDEntryPx px;
            FIX::MDEntrySize size;

            group.get(type);
            group.get(symbol);
            group.get(px);
            group.get(size);

            if (type == FIX::MDEntryType_TRADE) {
                m_ohlc.onPrice(symbol.getString(), px, (long)size);
                std::cout << "Trade: " << symbol << " Price=" << px << " Volume=" << (long)size << std::endl;
            }
        }
    }

    bool popWSUpdate(WSMessage& msg) {
        std::lock_guard<std::mutex> lock(m_wsMutex);
        if (m_wsQueue.empty()) return false;
        msg = m_wsQueue.front();
        m_wsQueue.pop();
        return true;
    }

private:
    void subscribe(const FIX::SessionID& sessionID, const std::string& symbol) {
        FIX44::MarketDataRequest request;
        request.set(FIX::MDReqID("MD_" + symbol));
        request.set(FIX::SubscriptionRequestType(FIX::SubscriptionRequestType_SNAPSHOT_PLUS_UPDATES));
        request.set(FIX::MarketDepth(1));
        request.set(FIX::MDUpdateType(FIX::MDUpdateType_INCREMENTAL_REFRESH));

        FIX44::MarketDataRequest::NoMDEntryTypes entryType;
        entryType.set(FIX::MDEntryType(FIX::MDEntryType_BID));
        request.addGroup(entryType);
        entryType.set(FIX::MDEntryType(FIX::MDEntryType_OFFER));
        request.addGroup(entryType);
        entryType.set(FIX::MDEntryType(FIX::MDEntryType_TRADE));
        request.addGroup(entryType);

        FIX44::MarketDataRequest::NoRelatedSym symbolGroup;
        symbolGroup.set(FIX::Symbol(symbol));
        request.addGroup(symbolGroup);

        FIX::Session::sendToTarget(request, sessionID);
        std::cout << "Subscribing to market data for: " << symbol << std::endl;
    }

    void pushWSUpdate(const std::string& symbol, double bid, double ask) {
        std::lock_guard<std::mutex> lock(m_wsMutex);
        WSMessage msg;
        msg.symbol = symbol;
        msg.bid = bid;
        msg.ask = ask;
        msg.timestamp = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        m_wsQueue.push(msg);
        if (m_wsQueue.size() > 100) m_wsQueue.pop(); // Prevent overflow
    }

    void checkStatusUpdate() {
        auto now = std::chrono::system_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - m_lastStatusUpdate).count() >= 60) {
            m_ohlc.printCurrentState();
            m_lastStatusUpdate = now;
        }
    }

    OHLCBarAggregator& m_ohlc;
    std::queue<WSMessage> m_wsQueue;
    std::mutex m_wsMutex;
    std::chrono::system_clock::time_point m_lastStatusUpdate;
};
