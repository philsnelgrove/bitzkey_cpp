#include "net/ProbeServer.hpp"

#include <fstream>
#include <stdexcept>

#include <httplib.h>

namespace bitzkey::net {

namespace {

// Whether `address`, a host with or without its port, names this computer.
bool here(const std::string& address) {
    for (const std::string name : {"127.0.0.1", "localhost", "[::1]"}) {
        if (address == name || address.rfind(name + ":", 0) == 0) return true;
    }
    return false;
}

// A web page open in a browser on this computer can send requests here too. Browsers say where such a request comes
// from, or that it crosses sites, and a page that gives its own name this computer's address still asks for that name.
bool from_elsewhere(const httplib::Request& request) {
    if (request.has_header("Host") && !here(request.get_header_value("Host"))) return true;
    const std::string crossing = request.get_header_value("Sec-Fetch-Site");
    if (crossing == "cross-site") return true;
    if (!request.has_header("Origin")) return false;
    const std::string origin = request.get_header_value("Origin");
    return origin.rfind("http://", 0) != 0 || !here(origin.substr(7));
}

}  // namespace

ProbeServer::ProbeServer(int port)
    : port_(port), probe_([this](const std::function<void(Simulation&)>& look) { run(look); }),
      server_(std::make_unique<httplib::Server>()) {
    // One request to a connection: a page's request is refused before its body is read, and what was left of it on the
    // connection would be taken for the next request, which could claim to come from here.
    server_->set_keep_alive_max_count(1);
    server_->set_pre_routing_handler([](const httplib::Request& request, httplib::Response& response) {
        if (!from_elsewhere(request)) return httplib::Server::HandlerResponse::Unhandled;
        response.status = 403;
        response.set_content(R"({"error":"only programs on this computer may ask, not web pages"})", "application/json");
        return httplib::Server::HandlerResponse::Handled;
    });
    probe_.install(*server_, "/probe");
    if (!server_->bind_to_port("127.0.0.1", port_)) throw std::runtime_error("the probe can't listen on port " + std::to_string(port_));
    thread_ = std::thread([this] { server_->listen_after_bind(); });
}

ProbeServer::~ProbeServer() {
    detach();
    server_->stop();
    if (thread_.joinable()) thread_.join();
}

void ProbeServer::attach(Simulation& world) {
    world.on_turn = [this, &world](const Simulation& turned) {
        probe_.after_turn(turned);
        if (events_) events_->turned(world);
    };
    world_ = &world;
    if (events_) events_->opened(world);
    std::lock_guard lock(mutex_);
    attached_ = true;
}

void ProbeServer::detach() {
    if (world_) {
        world_->on_turn = nullptr;
        if (events_) events_->closed(*world_);
        world_ = nullptr;
    }
    std::deque<std::shared_ptr<Task>> left;
    {
        std::lock_guard lock(mutex_);
        attached_ = false;
        left.swap(waiting_);
    }
    for (const auto& task : left) (*task)(nullptr);  // no world now: each fails
}

void ProbeServer::serve(Simulation& world) {
    std::deque<std::shared_ptr<Task>> due;
    {
        std::lock_guard lock(mutex_);
        due.swap(waiting_);
    }
    for (const auto& task : due) (*task)(&world);
}

void ProbeServer::run(const std::function<void(Simulation&)>& look) {
    auto task = std::make_shared<Task>([&look](Simulation* world) {
        if (!world) throw std::runtime_error("no world is running");
        look(*world);
    });
    std::future<void> done = task->get_future();
    {
        std::lock_guard lock(mutex_);
        if (!attached_) throw std::runtime_error("no world is running");
        waiting_.push_back(task);
    }
    done.get();  // served between turns, or failed as the world went; rethrows what the look threw
}

std::optional<int> ProbeServer::configured(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) return std::nullopt;
    try {
        const nlohmann::json settings = nlohmann::json::parse(in);
        const int port = settings.value("port", 0);
        if (port > 0 && port < 65536) return port;
    } catch (const std::exception&) {
    }
    return std::nullopt;
}

}  // namespace bitzkey::net
