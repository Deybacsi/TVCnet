// SPDX-License-Identifier: GPL-3.0-or-later
#include "tvcnet/codes.hpp"

namespace tvcnet {

const char* command_name(std::uint8_t code) {
    switch (code) {
    case cmd::kPing: return "PING";
    case cmd::kEcho: return "ECHO";
    case cmd::kStatus: return "STATUS";
    case cmd::kWifi: return "WIFI";
    case cmd::kGet: return "GET";
    case cmd::kNext: return "NEXT";
    case cmd::kClose: return "CLOSE";
    case cmd::kInfo: return "INFO";
    case cmd::kOpen: return "OPEN";
    case cmd::kSend: return "SEND";
    case cmd::kListen: return "LISTEN";
    case cmd::kTerm: return "TERM";
    case cmd::kFlist: return "FLIST";
    case cmd::kFread: return "FREAD";
    case cmd::kFwrite: return "FWRITE";
    case cmd::kFdel: return "FDEL";
    case cmd::kCalib: return "CALIB";
    case cmd::kWave: return "WAVE";
    case cmd::kRuns: return "RUNS";
    case cmd::kReport: return "REPORT";
    case cmd::kSkew: return "SKEW";
    default: return "?";
    }
}

const char* status_name(std::uint8_t code) {
    switch (code) {
    case status::kOk: return "OK";
    case status::kNone: return "NONE";
    case status::kBusy: return "BUSY";
    case status::kData: return "DATA";
    case status::kEnd: return "END";
    case status::kErrUnknown: return "ERR_UNKNOWN";
    case status::kErrParam: return "ERR_PARAM";
    case status::kErrNoWifi: return "ERR_NOWIFI";
    case status::kErrDns: return "ERR_DNS";
    case status::kErrConnect: return "ERR_CONNECT";
    case status::kErrHttp: return "ERR_HTTP";
    case status::kErrLost: return "ERR_LOST";
    case status::kErrNoFile: return "ERR_NOFILE";
    case status::kErrFull: return "ERR_FULL";
    case status::kErrStore: return "ERR_STORE";
    default: return "?";
    }
}

}  // namespace tvcnet
