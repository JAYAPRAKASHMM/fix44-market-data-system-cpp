#include <quickfix/Application.h>
#include <quickfix/MessageCracker.h>
#include <quickfix/Values.h>
#include <quickfix/Mutex.h>
#include <quickfix/SocketAcceptor.h>
#include <quickfix/SessionSettings.h>
#include <quickfix/FileStore.h>
#include <quickfix/FileLog.h>
#include <quickfix/fix44/MarketDataRequest.h>
#include <quickfix/fix44/MarketDataSnapshotFullRefresh.h>
#include <quickfix/fix44/MarketDataIncrementalRefresh.h>

#include <iostream>
#include <string>
#include <unordered_map>
#include <set>
#include <chrono>
#include <thread>
#include <random>
#include <atomic>
#include <mutex>

class MarketDataSimulator : public FIX::Application, public FIX::MessageCracker {
public:
    MarketDataSimulator() : m_running(true) {
        m_prices["EURUSD"] = 1.08500;
        m_prices["GBPUSD"] = 1.27000;
        m_prices["USDJPY"] = 150.000;

        m_updateThread = std::thread(&MarketDataSimulator::priceUpdateLoop, this);
    }

    ~MarketDataSimulator() {
        m_running = false;
        if (m_updateThread.joinable()) m_updateThread.join();
    }

    // FIX::Application overrides
    void onCreate(const FIX::SessionID& sessionID) override {
        std::cout << "Session created: " << sessionID << std::endl;
    }

    void onLogon(const FIX::SessionID& sessionID) override {
        std::cout << "Logon: " << sessionID << std::endl;
    }

    void onLogout(const FIX::SessionID& sessionID) override {
        std::cout << "Logout: " << sessionID << std::endl;
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& pair : m_subscriptions) {
            pair.second.erase(sessionID);
        }
    }

    void toAdmin(FIX::Message&, const FIX::SessionID&) override {}
    void toApp(FIX::Message&, const FIX::SessionID&) override {}
    void fromAdmin(const FIX::Message&, const FIX::SessionID&) override {}
    void fromApp(const FIX::Message& message, const FIX::SessionID& sessionID) override {
        crack(message, sessionID);
    }

    // MessageCracker overrides
    void onMessage(const FIX44::MarketDataRequest& message, const FIX::SessionID& sessionID) override {
        std::cout << "Received Market Data Request" << std::endl;

        FIX::MDReqID mdReqID;
        FIX::SubscriptionRequestType subType;
        FIX::NoRelatedSym noRelatedSym;

        message.get(mdReqID);
        message.get(subType);
        message.get(noRelatedSym);

        FIX44::MarketDataRequest::NoRelatedSym group;
        for (int i = 1; i <= noRelatedSym; ++i) {
            message.getGroup(i, group);
            FIX::Symbol symbol;
            group.get(symbol);

            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_prices.count(symbol.getString())) {
                if (subType == FIX::SubscriptionRequestType_SNAPSHOT_PLUS_UPDATES) {
                    m_subscriptions[symbol.getString()].insert(sessionID);
                    std::cout << "Subscribed: " << symbol << std::endl;
                }
                sendSnapshot(symbol.getString(), sessionID, mdReqID.getString());
                std::cout << "Sent snapshot for " << symbol << " @ " << m_prices[symbol] << std::endl;
            }
        }
    }

private:
    void sendSnapshot(const std::string& symbol, const FIX::SessionID& sessionID, const std::string& mdReqID) {
        FIX44::MarketDataSnapshotFullRefresh snapshot;
        snapshot.set(FIX::MDReqID(mdReqID));
        snapshot.set(FIX::Symbol(symbol));

        double price = m_prices[symbol];

        // Bid
        FIX44::MarketDataSnapshotFullRefresh::NoMDEntries bidGroup;
        bidGroup.set(FIX::MDEntryType(FIX::MDEntryType_BID));
        bidGroup.set(FIX::MDEntryPx(price - 0.0002));
        snapshot.addGroup(bidGroup);

        // Offer
        FIX44::MarketDataSnapshotFullRefresh::NoMDEntries offerGroup;
        offerGroup.set(FIX::MDEntryType(FIX::MDEntryType_OFFER));
        offerGroup.set(FIX::MDEntryPx(price + 0.0002));
        snapshot.addGroup(offerGroup);

        // Trade
        FIX44::MarketDataSnapshotFullRefresh::NoMDEntries tradeGroup;
        tradeGroup.set(FIX::MDEntryType(FIX::MDEntryType_TRADE));
        tradeGroup.set(FIX::MDEntryPx(price));
        snapshot.addGroup(tradeGroup);

        FIX::Session::sendToTarget(snapshot, sessionID);
    }

    void priceUpdateLoop() {
        std::default_random_engine generator;
        std::uniform_real_distribution<double> walk(-0.0001, 0.0001);
        std::uniform_int_distribution<long> volDist(10000, 100000);

        while (m_running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));

            std::lock_guard<std::mutex> lock(m_mutex);
            for (auto& pair : m_prices) {
                const std::string& symbol = pair.first;
                double& price = pair.second;

                // Adjust walk for JPY
                double step = walk(generator);
                if (symbol == "USDJPY") step *= 100.0;
                price += step;

                auto it = m_subscriptions.find(symbol);
                if (it != m_subscriptions.end() && !it->second.empty()) {
                    long volume = volDist(generator);
                    broadcastUpdate(symbol, price, volume, it->second);
                    std::cout << "Update: " << symbol << " = " << price << std::endl;
                }
            }
        }
    }

    void broadcastUpdate(const std::string& symbol, double price, long volume, const std::set<FIX::SessionID>& sessions) {
        FIX44::MarketDataIncrementalRefresh refresh;
        FIX44::MarketDataIncrementalRefresh::NoMDEntries group;
        group.set(FIX::MDUpdateAction(FIX::MDUpdateAction_NEW));
        group.set(FIX::MDEntryType(FIX::MDEntryType_TRADE));
        group.set(FIX::Symbol(symbol));
        group.set(FIX::MDEntryPx(price));
        group.set(FIX::MDEntrySize(volume));
        refresh.addGroup(group);

        for (const auto& sessionID : sessions) {
            FIX::Session::sendToTarget(refresh, sessionID);
        }
    }

    std::unordered_map<std::string, double> m_prices;
    std::unordered_map<std::string, std::set<FIX::SessionID>> m_subscriptions;
    std::mutex m_mutex;
    std::atomic<bool> m_running;
    std::thread m_updateThread;
};

int main(int argc, char** argv) {
    try {
        std::cout << "Starting FIX Market Data Simulator..." << std::endl;
        FIX::SessionSettings settings("server.cfg");
        MarketDataSimulator application;
        FIX::FileStoreFactory storeFactory(settings);
        FIX::FileLogFactory logFactory(settings);
        FIX::SocketAcceptor acceptor(application, storeFactory, settings, logFactory);

        acceptor.start();
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        acceptor.stop();
    }
    catch (std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
