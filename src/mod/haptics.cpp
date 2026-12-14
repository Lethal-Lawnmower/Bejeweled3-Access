// What is sent, one message each (columns and rows count from 0 at the top left):
//   board 1 | board 0                      a board opened | closed
//   cursor COLUMN ROW COLOUR FLAGS          the cursor moved, and what is under it
//   select COLUMN 1|0                       a gem was selected | let go
//   clear COUNT COLUMN CHAIN                gems left the board together: how many, their
//                                           average column, and the cascade step (1 = the match)
//   boom COLUMN ROW FLAGS                   a special gem went off
//   special COLUMN ROW FLAGS                a special gem was made
//   land COLUMN ROW SPEED                   a falling gem came to rest
//   badswap COLUMN                          a swap that matched nothing

#include <winsock2.h>
#include <windows.h>

#include "haptics.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "../haptics/bejeweled_effects.h"
#include "../haptics/pad_output.h"
#include "board_layout.h"
#include "game_memory.h"
#include "log.h"
#include "settings.h"

namespace {

constexpr u_short kPort = 47803;
constexpr uintptr_t kApp = 0x008E1730;  // gApp global (docs/re/hud.md)

// Offsets as in board_access.cpp, with the same evidence (docs/re/board-state.md).
constexpr int kCursorCol = 0x2C44, kCursorRow = 0x2C48;
constexpr int kMovesBegin = 0xC48, kMovesEnd = 0xC4C, kMoveRecordSize = 0xD8;
constexpr int kMoveCascadeStat = 0x40 + 4 * 0x1B;
constexpr int kStatSwapsTried = 15, kStatLegalMoves = 20;
constexpr int kPieceId = 0x04, kPieceFall = 0x1C, kPieceColour = 0x220, kPieceFlags = 0x228, kPieceSelected = 0x23C;
constexpr uint32_t kSpecialFlags = 0x1 | 0x2 | 0x4;  // flame, hypercube, star

struct Gem {
    int cell = 0, colour = -1;
    uint32_t flags = 0;
    float fall = 0;
    bool selected = false;
};

struct Board {
    std::map<int, Gem> gems;  // by the game's own gem id, which survives falling
    int cursorCol = -1, cursorRow = -1, cascade = 0, tried = 0, legal = 0;
};

// Set before the pad starts, then used only by the thread that makes effects.
haptics::Strengths g_strengths;
haptics::Random g_random;
haptics::PadOutput* g_pad = nullptr;  // when the mod plays the effects itself
SOCKET g_socket = INVALID_SOCKET;     // when another program does
bool g_failed = false;
uintptr_t g_board = 0;
Board g_before;
bool g_haveBefore = false;

void Send(const char* format, ...) {
    char text[96];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (length <= 0 || length >= (int)sizeof text) return;
    if (g_pad) {
        if (!std::strcmp(text, "board 1")) return g_pad->Start();
        if (!std::strcmp(text, "board 0")) return g_pad->Stop();
        const bool big = !std::strncmp(text, "clear", 5) || !std::strncmp(text, "boom", 4);
        return g_pad->Play([message = std::string(text)] { return haptics::EffectFor(message.c_str(), g_strengths, &g_random); },
                           !big);
    }
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(kPort);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    // Nobody listening is normal and not an error.
    sendto(g_socket, text, length, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
}

bool Open() {
    if (g_pad || g_socket != INVALID_SOCKET) return true;
    if (g_failed) return false;
    const Settings& settings = CurrentSettings();
    if (settings.haptics == Haptics::Controller) {
        g_strengths = {settings.hapticCursor / 100.0, settings.hapticExplosion / 100.0,
                       settings.hapticLanding / 100.0};
        g_random.seed(GetTickCount());
        g_pad = new haptics::PadOutput(Log);
        Log("haptics: on, strengths %d %d %d", settings.hapticCursor, settings.hapticExplosion, settings.hapticLanding);
        return true;
    }
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) == 0) g_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nonBlocking = 1;
    if (g_socket == INVALID_SOCKET || ioctlsocket(g_socket, FIONBIO, &nonBlocking) != 0) {
        g_failed = true;
        Log("haptics: could not open a socket (error %d); off for this session", WSAGetLastError());
        return false;
    }
    Log("haptics: sending board events to this computer, port %d", kPort);
    return true;
}

bool Read(uintptr_t board, Board* out) {
    for (int cell = 0; cell < 64; ++cell) {
        uint32_t piece;
        if (!ReadU32(board + board::kGrid + 4 * cell, &piece)) return false;
        if (!piece) continue;
        int32_t id;
        uint8_t selected;
        Gem gem;
        gem.cell = cell;
        if (!ReadI32(piece + kPieceId, &id) || !ReadI32(piece + kPieceColour, &gem.colour) ||
            !ReadU32(piece + kPieceFlags, &gem.flags) || !ReadU8(piece + kPieceSelected, &selected) ||
            !ReadU32(piece + kPieceFall, reinterpret_cast<uint32_t*>(&gem.fall)))
            return false;
        gem.selected = selected != 0;
        out->gems[id] = gem;
    }
    uint32_t first, last;
    if (!ReadI32(board + kCursorCol, &out->cursorCol) || !ReadI32(board + kCursorRow, &out->cursorRow) ||
        !ReadI32(board + board::kStats + 4 * kStatSwapsTried, &out->tried) ||
        !ReadI32(board + board::kStats + 4 * kStatLegalMoves, &out->legal) ||
        !ReadU32(board + kMovesBegin, &first) || !ReadU32(board + kMovesEnd, &last))
        return false;
    if (last >= first && (last - first) % kMoveRecordSize == 0 && (last - first) / kMoveRecordSize < 64) {
        for (uint32_t move = first; move < last; move += kMoveRecordSize) {
            int32_t passes;
            if (ReadI32(move + kMoveCascadeStat, &passes) && passes > out->cascade) out->cascade = passes;
        }
    }
    return true;
}

const Gem* At(const Board& board, int column, int row) {
    for (const auto& entry : board.gems)
        if (entry.second.cell == column + 8 * row) return &entry.second;
    return nullptr;
}

void Compare(const Board& before, const Board& now) {
    int cleared = 0, columns = 0;
    for (const auto& entry : before.gems) {
        if (now.gems.count(entry.first)) continue;
        const Gem& gem = entry.second;
        ++cleared;
        columns += gem.cell % 8;
        if (gem.flags & kSpecialFlags) Send("boom %d %d %u", gem.cell % 8, gem.cell / 8, gem.flags);
    }
    if (cleared) Send("clear %d %.2f %d", cleared, columns / (double)cleared, now.cascade > 1 ? now.cascade : 1);

    for (const auto& entry : now.gems) {
        const Gem& gem = entry.second;
        auto old = before.gems.find(entry.first);
        if (old == before.gems.end()) continue;
        int column = gem.cell % 8, row = gem.cell / 8;
        if (old->second.fall > 0 && gem.fall == 0) Send("land %d %d %.1f", column, row, old->second.fall);
        if (gem.flags & kSpecialFlags & ~old->second.flags) Send("special %d %d %u", column, row, gem.flags);
        if (gem.selected != old->second.selected) Send("select %d %d", column, gem.selected ? 1 : 0);
    }

    if (now.tried > before.tried && now.legal == before.legal) Send("badswap %d", now.cursorCol < 0 ? 3 : now.cursorCol);
    bool moved = now.cursorCol != before.cursorCol || now.cursorRow != before.cursorRow;
    if (moved && now.cursorCol >= 0 && now.cursorCol < 8 && now.cursorRow >= 0 && now.cursorRow < 8) {
        const Gem* gem = At(now, now.cursorCol, now.cursorRow);
        if (gem) Send("cursor %d %d %d %u", now.cursorCol, now.cursorRow, gem->colour, gem->flags);
    }
}

}  // namespace

void HapticsTick() {
    if (CurrentSettings().haptics == Haptics::Off || !Open()) return;
    uint32_t app = 0, board = 0;
    if (!ReadU32(kApp, &app) || !app || !ReadU32(app + board::kAppBoard, &board)) board = 0;
    if (board != g_board) {
        // The class is checked once per board, so a stale pointer is never trusted.
        if (g_board) Send("board 0");
        g_board = board;
        g_haveBefore = false;
        if (board && !IsKindOf(board, "Board")) {
            Log("haptics: the board pointer is not a Board; ignored");
        } else if (board) {
            Send("board 1");
        }
    }
    if (!board || !IsKindOf(board, "Board")) return;
    Board now;
    if (!Read(board, &now)) {
        g_haveBefore = false;  // unknown: compare nothing until a full read works again
        return;
    }
    if (g_haveBefore) Compare(g_before, now);
    g_before = now;
    g_haveBefore = true;
}
