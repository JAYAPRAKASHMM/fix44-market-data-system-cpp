#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/asio/dispatch.hpp>
#include <boost/asio/strand.hpp>
#include <quickfix/FileStore.h>
#include <quickfix/FileLog.h>
#include <quickfix/SocketInitiator.h>
#include <quickfix/SessionSettings.h>

#include "FIXMarketDataApp.h"
#include <windows.h>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <thread>

namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
namespace net = boost::asio;
using tcp = boost::asio::ip::tcp;

class WSSession : public std::enable_shared_from_this<WSSession> {
    websocket::stream<beast::tcp_stream> ws_;
    beast::flat_buffer buffer_;

public:
    explicit WSSession(tcp::socket&& socket) : ws_(std::move(socket)) {}

    void run() {
        ws_.async_accept([self = shared_from_this()](beast::error_code ec) {
            if (!ec) self->do_read();
        });
    }

    void send(const std::string& message) {
        auto msg = std::make_shared<std::string>(message);
        ws_.async_write(net::buffer(*msg), [self = shared_from_this(), msg](beast::error_code ec, std::size_t) {
            // Ignore for now
        });
    }

private:
    void do_read() {
        ws_.async_read(buffer_, [self = shared_from_this()](beast::error_code ec, std::size_t) {
            if (!ec) self->do_read();
        });
    }
};

class WSServer {
    net::io_context& ioc_;
    tcp::acceptor acceptor_;
    std::vector<std::shared_ptr<WSSession>> sessions_;

    std::mutex sessionMutex_;

public:
    WSServer(net::io_context& ioc, tcp::endpoint endpoint)
        : ioc_(ioc), acceptor_(net::make_strand(ioc)) {
        beast::error_code ec;
        acceptor_.open(endpoint.protocol(), ec);
        acceptor_.set_option(net::socket_base::reuse_address(true), ec);
        acceptor_.bind(endpoint, ec);
        acceptor_.listen(net::socket_base::max_listen_connections, ec);
        do_accept();
    }

    void broadcast(const std::string& message) {
        std::lock_guard<std::mutex> lock(sessionMutex_);
        for (auto it = sessions_.begin(); it != sessions_.end(); ) {
            // In a real system, we'd check if session is still alive
            (*it)->send(message);
            ++it;
        }
    }

private:
    void do_accept() {
        acceptor_.async_accept(net::make_strand(ioc_), [this](beast::error_code ec, tcp::socket socket) {
            if (!ec) {
                auto session = std::make_shared<WSSession>(std::move(socket));
                {
                    std::lock_guard<std::mutex> lock(sessionMutex_);
                    sessions_.push_back(session);
                }
                session->run();
            }
            do_accept();
        });
    }
};

// Global for signal handling
std::atomic<bool> g_running(true);
OHLCBarAggregator* g_ohlc = nullptr;
FIX::SocketInitiator* g_initiator = nullptr;

BOOL WINAPI ConsoleHandler(DWORD dwType) {
    if (dwType == CTRL_C_EVENT || dwType == CTRL_BREAK_EVENT) {
        std::cout << "\nShutdown signal received..." << std::endl;
        g_running = false;
        if (g_initiator) g_initiator->stop();
        if (g_ohlc) g_ohlc->flushAll();
        return TRUE;
    }
    return FALSE;
}

int main(int argc, char** argv) {
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);

    try {
        std::cout << "Starting FIX Market Data Client..." << std::endl;
        OHLCBarAggregator ohlc;
        g_ohlc = &ohlc;

        FIX::SessionSettings settings("client.cfg");
        FIXMarketDataApp app(ohlc);
        FIX::FileStoreFactory storeFactory(settings);
        FIX::FileLogFactory logFactory(settings);
        FIX::SocketInitiator initiator(app, storeFactory, settings, logFactory);
        g_initiator = &initiator;

        net::io_context ioc;
        WSServer wsServer(ioc, {tcp::v4(), 9002});

        std::thread wsThread([&ioc]() { ioc.run(); });
        initiator.start();

        while (g_running) {
            WSMessage msg;
            while (app.popWSUpdate(msg)) {
                std::stringstream ss;
                ss << "{\"symbol\":\"" << msg.symbol << "\",\"bid\":" << msg.bid 
                   << ",\"ask\":" << msg.ask << ",\"timestamp\":" << msg.timestamp << "}";
                wsServer.broadcast(ss.str());
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        initiator.stop();
        ioc.stop();
        if (wsThread.joinable()) wsThread.join();
        std::cout << "Client shut down cleanly." << std::endl;
    }
    catch (std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
