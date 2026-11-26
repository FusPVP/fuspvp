// fuspvp_loadbot - FusPvP network load test: N bots connect to a SkyMP server
// over the REAL network (SLikeNet UDP, same code and message encoding as the
// game client: MpClientPlugin), log in (server in offlineMode, profileId),
// then move like a player (position every 130 ms, attack animation every
// ~2 s). Prints every second what the bots receive from the server (= what
// the server sends out): messages/s and bytes/s.
//
// Usage: fuspvp_loadbot <host> <port> <phases> <cluster|spread> <centerX> <centerY>
//   phases: "20:45,50:45,100:45" = 20 bots for 45 s, then 50, then 100...
//   cluster: every bot within 20 m of (centerX, centerY);
//   spread : random walk within 1500 m of (centerX, centerY).
// Bots stay connected from one phase to the next (only new ones are added).

#include "Config.h"
#include "MessageSerializerFactory.h"
#include "MsgType.h"
#include "Networking.h"
#include "CreateActorMessage.h"
#include "CustomPacketMessage.h"
#include "TeleportMessage.h"
#include "TeleportMessage2.h"
#include <nlohmann/json.hpp>
#include <slikenet/BitStream.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {
constexpr int kMoveEveryMs = 130; // skymp5-client sendMovementRateMs
constexpr double kRunSpeed = 350; // units / s
constexpr uint32_t kProfileBase = 900000;

MessageSerializer& Serializer()
{
  static auto s = MessageSerializerFactory::CreateMessageSerializer();
  return *s;
}

std::mt19937& Rng()
{
  static std::mt19937 rng(1234);
  return rng;
}

double Uniform(double a, double b)
{
  return std::uniform_real_distribution<double>(a, b)(Rng());
}

struct Totals
{
  uint64_t messages = 0;
  uint64_t bytes = 0;
  uint64_t sent = 0;
};

struct Bot
{
  std::shared_ptr<Networking::IClient> cl;
  uint32_t profileId = 0;
  bool connected = false;
  bool loggedIn = false;
  bool hasActor = false;
  bool retry = false; // connection refused: reconnect later
  uint32_t idx = 0;
  uint32_t worldOrCell = 0x3c;
  double pos[3] = { 0, 0, 0 };
  double target[2] = { 0, 0 };
  uint32_t anim = 0;
  Totals* totals = nullptr;
};

void SendJson(Bot& b, const nlohmann::json& j, bool reliable)
{
  SLNet::BitStream stream;
  Serializer().Serialize(j.dump().c_str(), stream);
  b.cl->Send(stream.GetData(), stream.GetNumberOfBytesUsed(), reliable);
  b.totals->sent++;
}

void OnPacket(void* state, Networking::PacketType type,
              Networking::PacketData data, size_t length, const char*)
{
  auto& b = *reinterpret_cast<Bot*>(state);
  if (type == Networking::PacketType::ClientSideConnectionAccepted) {
    b.connected = true;
    nlohmann::json content = { { "customPacketType", "loginWithSkympIo" },
                               { "gameData", { { "profileId", b.profileId } } } };
    SendJson(b, { { "t", static_cast<int>(MsgType::CustomPacket) },
                  { "contentJsonDump", content.dump() } },
             true);
    b.loggedIn = true;
    return;
  }
  if (type == Networking::PacketType::ClientSideDisconnect ||
      type == Networking::PacketType::ClientSideConnectionFailed ||
      type == Networking::PacketType::ClientSideConnectionDenied) {
    // All bots share one IP: the server rejects part of a burst of
    // connections from a single address. Retry (real players have their own IP).
    b.connected = false;
    b.hasActor = false;
    b.retry = true;
    return;
  }
  if (type != Networking::PacketType::Message) {
    return;
  }
  b.totals->messages++;
  b.totals->bytes += length;
  auto result = Serializer().Deserialize(data, length);
  if (!result) {
    return;
  }
  if (result->msgType == MsgType::CustomPacket) {
    // Existing character: FusPvP asks "Play / Delete" before spawning.
    auto* m = reinterpret_cast<CustomPacketMessage*>(result->message.get());
    if (m->contentJsonDump.find("fuspvpCharSelect") != std::string::npos) {
      nlohmann::json content = { { "customPacketType", "fuspvpCharChoice" },
                                 { "choice", "play" } };
      SendJson(b, { { "t", static_cast<int>(MsgType::CustomPacket) },
                    { "contentJsonDump", content.dump() } },
               true);
    }
  } else if (result->msgType == MsgType::CreateActor) {
    auto* m = reinterpret_cast<CreateActorMessage*>(result->message.get());
    if (m->isMe) {
      b.hasActor = true;
      b.idx = m->idx;
      b.worldOrCell = m->transform.worldOrCell;
      for (int i = 0; i < 3; ++i) {
        b.pos[i] = m->transform.pos[i];
      }
      b.target[0] = b.pos[0];
      b.target[1] = b.pos[1];
    }
  } else if (result->msgType == MsgType::Teleport2) {
    // Movement refused by the server (MovementValidation): back to its position.
    auto* m = reinterpret_cast<TeleportMessage2*>(result->message.get());
    if (b.hasActor) {
      for (int i = 0; i < 3; ++i) {
        b.pos[i] = m->pos[i];
      }
      b.worldOrCell = m->worldOrCell;
      b.target[0] = b.pos[0];
      b.target[1] = b.pos[1];
    }
  } else if (result->msgType == MsgType::Teleport) {
    // Pushed back by the server (play area limit, full point...).
    auto* m = reinterpret_cast<TeleportMessage*>(result->message.get());
    if (b.hasActor && m->idx == b.idx) {
      for (int i = 0; i < 3; ++i) {
        b.pos[i] = m->pos[i];
      }
      b.worldOrCell = m->worldOrCell;
      b.target[0] = b.pos[0];
      b.target[1] = b.pos[1];
    }
  }
}

void PickTarget(Bot& b, bool cluster, double cx, double cy)
{
  double radius = cluster ? 20 * 70 : 1500 * 70;
  double a = Uniform(0, 6.2831853);
  double r = Uniform(0, radius);
  b.target[0] = cx + std::cos(a) * r;
  b.target[1] = cy + std::sin(a) * r;
}

void Move(Bot& b, bool cluster, double cx, double cy)
{
  double dx = b.target[0] - b.pos[0];
  double dy = b.target[1] - b.pos[1];
  double dist = std::hypot(dx, dy);
  double step = kRunSpeed * kMoveEveryMs / 1000.0;
  if (dist < step) {
    PickTarget(b, cluster, cx, cy);
    dx = b.target[0] - b.pos[0];
    dy = b.target[1] - b.pos[1];
    dist = std::max(std::hypot(dx, dy), 1.0);
  }
  b.pos[0] += dx / dist * step;
  b.pos[1] += dy / dist * step;
  double angle = std::atan2(dx, dy) * 180 / 3.14159265;
  SendJson(b,
           { { "t", static_cast<int>(MsgType::UpdateMovement) },
             { "idx", b.idx },
             { "data",
               { { "worldOrCell", b.worldOrCell },
                 { "pos", { b.pos[0], b.pos[1], b.pos[2] } },
                 { "rot", { 0, 0, angle } },
                 { "direction", angle },
                 { "healthPercentage", 1 },
                 { "speed", kRunSpeed },
                 { "runMode", "Running" },
                 { "isInJumpState", false },
                 { "isSneaking", false },
                 { "isBlocking", false },
                 { "isWeapDrawn", true },
                 { "isDead", false } } } },
           false);
  if (Uniform(0, 1) < kMoveEveryMs / 2000.0) {
    SendJson(b,
             { { "t", static_cast<int>(MsgType::UpdateAnimation) },
               { "idx", b.idx },
               { "data",
                 { { "animEventName", "attackStart" },
                   { "numChanges", ++b.anim } } } },
             false);
  }
}
}

int main(int argc, char** argv)
{
  if (argc < 7) {
    std::printf("usage: fuspvp_loadbot <host> <port> <n:s,n:s,...> "
                "<cluster|spread> <centerX> <centerY>\n");
    return 1;
  }
  const char* host = argv[1];
  auto port = static_cast<unsigned short>(std::stoi(argv[2]));
  std::vector<std::pair<int, int>> phases;
  {
    std::string s = argv[3];
    size_t start = 0;
    while (start < s.size()) {
      size_t comma = s.find(',', start);
      std::string item = s.substr(start, comma - start);
      size_t colon = item.find(':');
      phases.push_back({ std::stoi(item.substr(0, colon)),
                         std::stoi(item.substr(colon + 1)) });
      if (comma == std::string::npos) {
        break;
      }
      start = comma + 1;
    }
  }
  bool cluster = std::string(argv[4]) == "cluster";
  double cx = std::stod(argv[5]);
  double cy = std::stod(argv[6]);
  std::string password = kNetworkingPasswordPrefix;

  Totals totals;
  std::vector<std::unique_ptr<Bot>> bots;
  using Clock = std::chrono::steady_clock;
  auto lastStat = Clock::now();
  auto lastMove = Clock::now();
  auto lastRetry = Clock::now();
  Totals lastTotals;

  for (size_t p = 0; p < phases.size(); ++p) {
    auto [count, durationS] = phases[p];
    std::printf("PHASE %d bots %s %d s\n", count, cluster ? "cluster" : "spread",
                durationS);
    std::fflush(stdout);
    auto phaseEnd = Clock::now() + std::chrono::seconds(durationS);
    while (Clock::now() < phaseEnd) {
      // Ramp up: one new connection every 50 ms.
      if (static_cast<int>(bots.size()) < count) {
        auto b = std::make_unique<Bot>();
        b->profileId = kProfileBase + static_cast<uint32_t>(bots.size());
        b->totals = &totals;
        b->cl = Networking::CreateClient(host, port, 10000, password.data());
        bots.push_back(std::move(b));
      }
      for (auto& b : bots) {
        b->cl->Tick(OnPacket, b.get());
      }
      auto now = Clock::now();
      // Reconnect refused bots, at most one every 200 ms (spread over time).
      if (now - lastRetry >= std::chrono::milliseconds(200)) {
        for (auto& b : bots) {
          if (b->retry) {
            b->retry = false;
            b->cl = Networking::CreateClient(host, port, 10000, password.data());
            lastRetry = now;
            break;
          }
        }
      }
      if (now - lastMove >= std::chrono::milliseconds(kMoveEveryMs)) {
        lastMove = now;
        for (auto& b : bots) {
          if (b->hasActor) {
            if (cluster &&
                std::hypot(b->pos[0] - cx, b->pos[1] - cy) > 25 * 70 &&
                std::hypot(b->target[0] - cx, b->target[1] - cy) > 25 * 70) {
              PickTarget(*b, true, cx, cy); // walk to the cluster first
            }
            Move(*b, cluster, cx, cy);
          }
        }
      }
      if (now - lastStat >= std::chrono::seconds(1)) {
        double s = std::chrono::duration<double>(now - lastStat).count();
        int actors = 0, connected = 0;
        double nearCenter = 0;
        for (auto& b : bots) {
          connected += b->connected;
          actors += b->hasActor;
          nearCenter += std::hypot(b->pos[0] - cx, b->pos[1] - cy) < 60 * 70;
        }
        std::printf("STAT bots %zu connected %d actors %d near %d recv_msg_s %.0f "
                    "recv_kB_s %.1f sent_msg_s %.0f\n",
                    bots.size(), connected, actors, static_cast<int>(nearCenter),
                    (totals.messages - lastTotals.messages) / s,
                    (totals.bytes - lastTotals.bytes) / 1024.0 / s,
                    (totals.sent - lastTotals.sent) / s);
        std::fflush(stdout);
        lastTotals = totals;
        lastStat = now;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }
  std::printf("DONE\n");
  return 0;
}
