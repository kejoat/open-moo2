// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fuzzer of the closed room (review #636): random scripts from a grammar, random limits, memory that runs out at a
// random allocation. Every script runs twice and must give the same result. Built apart from the game, together with
// Lua itself under AddressSanitizer and UndefinedBehaviorSanitizer (tests/scripting/review/CMakeLists.txt).
// clang-format off
//   room_fuzz SEED SECONDS WORKFILE [v]  WORKFILE keeps the script that runs now, so a crash leaves it behind
//   room_fuzz --alloc FILE...            lets every single allocation of these scripts fail, one after the other
//   room_fuzz --twice FILE               looks for differences between 40 runs of one script
//   room_fuzz --short FILE               no memory for one or two requests in a row, at every place: other orders?
//   room_fuzz --run FILE                 one script with the limits of the game
//   room_fuzz --script SEED              writes the script of this number, for a comparison of several builds
// clang-format on
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <new>
#include <random>
#include <string>
#include <vector>

#include "../fake_campaign.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using namespace openmoo2::scripting;

// The room's allocator and `new` ask here; the failing one is chosen by number.
namespace review {
std::uint64_t allocations = 0;
std::uint64_t fail_at = 0;  // 0 = never
bool fail_two = false;      // the second try fails too, then the system has memory again
bool fail_on = false;       // all later ones fail too
bool armed = false;
std::vector<std::size_t>* sizes = nullptr;  // --twice: every request of the room
bool refuse() {
    if (!armed)
        return false;
    ++allocations;
    return fail_at != 0 &&
           (allocations == fail_at || (fail_two && allocations == fail_at + 1) || (fail_on && allocations > fail_at));
}
}  // namespace review

void* review_realloc(void* block, std::size_t size) {
    if (review::armed && review::sizes != nullptr)
        review::sizes->push_back(size);
    return review::refuse() ? nullptr : std::realloc(block, size);
}
void* operator new(std::size_t size) {
    void* block = review::refuse() ? nullptr : std::malloc(size != 0 ? size : 1);
    if (block == nullptr)
        throw std::bad_alloc();
    return block;
}
void operator delete(void* block) noexcept {
    std::free(block);
}
void operator delete(void* block, std::size_t) noexcept {
    std::free(block);
}

namespace {

struct Generator {
    std::mt19937_64 random;
    int depth = 0;
    explicit Generator(std::uint64_t seed) : random(seed) {}

    std::uint64_t below(std::uint64_t n) { return random() % n; }
    bool chance(unsigned percent) { return below(100) < percent; }
    template <class T>
    std::string pick(std::initializer_list<T> list) {
        return std::string(*(list.begin() + static_cast<std::ptrdiff_t>(below(list.size()))));
    }

    std::string name() { return pick({"a", "b", "c", "d", "e", "f", "t", "u", "s", "g", "x"}); }
    std::string number() {
        return pick({"0",
                     "1",
                     "2",
                     "3",
                     "7",
                     "-1",
                     "-2",
                     "10",
                     "31",
                     "63",
                     "64",
                     "100",
                     "255",
                     "1000",
                     "4095",
                     "20000",
                     "65535",
                     "2^31",
                     "2^53",
                     "1e308",
                     "5e-324",
                     "0/0",
                     "1/0",
                     "-1/0",
                     "-0.0",
                     "0.5",
                     "3.0",
                     "math.maxinteger",
                     "math.mininteger",
                     "math.maxinteger-1",
                     "0x7fffffff",
                     "0xffffffff",
                     "1e15",
                     "2.5"});
    }
    std::string text() {
        return pick({"''",
                     "'a'",
                     "'%d'",
                     "'%s'",
                     "'%5.2s'",
                     "'%q'",
                     "'%a'",
                     "'%g'",
                     "'%99.99f'",
                     "'%i'",
                     "'%c'",
                     "'%x'",
                     "'(a*)%1'",
                     "'%b()'",
                     "'%f[%w]'",
                     "'[%a-]'",
                     "'[^%s]*'",
                     "'.-'",
                     "'a-b'",
                     "'()'",
                     "'(()'",
                     "'%'",
                     "'['",
                     "'[a'",
                     "'^a+$'",
                     "'\\0'",
                     "'\\xff\\xfe'",
                     "'\\xc3\\x80\\x80'",
                     "'\\u{7FFFFFFF}'",
                     "utf8.charpattern",
                     "'0x1p4'",
                     "'1e400'",
                     "'0x'",
                     "' 12 '",
                     "'nan'",
                     "'inf'",
                     "'__index'",
                     "'n'",
                     "'x'",
                     "'%0%1%2'",
                     "'%%'",
                     "'player'",
                     "'count'",
                     "string.rep('a',1000)",
                     "string.rep('ab',500,'-')",
                     "string.rep('(',300)",
                     "string.rep('\\0',70)",
                     "string.rep('a?',30)",
                     "string.rep('x',40)",
                     "string.rep('x',41)"});
    }
    std::string library() {
        return pick({"assert",         "error",
                     "ipairs",         "next",
                     "pairs",          "pcall",
                     "xpcall",         "select",
                     "type",           "tostring",
                     "tonumber",       "rawequal",
                     "rawget",         "rawset",
                     "rawlen",         "getmetatable",
                     "setmetatable",   "print",
                     "string.byte",    "string.char",
                     "string.find",    "string.format",
                     "string.gmatch",  "string.gsub",
                     "string.len",     "string.lower",
                     "string.match",   "string.rep",
                     "string.reverse", "string.sub",
                     "string.upper",   "table.concat",
                     "table.create",   "table.insert",
                     "table.move",     "table.pack",
                     "table.remove",   "table.sort",
                     "table.unpack",   "utf8.char",
                     "utf8.codes",     "utf8.codepoint",
                     "utf8.len",       "utf8.offset",
                     "math.abs",       "math.ceil",
                     "math.floor",     "math.fmod",
                     "math.max",       "math.min",
                     "math.sqrt",      "math.tointeger",
                     "math.type",      "math.ult",
                     "game.treasury",  "game.counter",
                     "game.turn",      "act.message",
                     "act.add",        "act.set_flag",
                     "act.end_map",    "on"});
    }
    std::string metatable() {
        std::string out = "{";
        const auto count = 1 + below(4);
        for (std::uint64_t i = 0; i < count; ++i) {
            const std::string event =
                pick({"__index", "__newindex", "__call",  "__eq",       "__lt",   "__le",    "__concat",
                      "__add",   "__unm",      "__close", "__tostring", "__name", "__pairs", "__metatable",
                      "__idiv",  "__shl",      "__band",  "__len",      "__gc",   "__mode"});
            if (event == "__len") {
                const std::string answer = pick({"0", "3", "-1", "1000", "2^40|0", "'x'", "1.5"});
                // Sometimes another answer every second time.
                out += "__len=function() " +
                       (chance(50) ? "return " + answer : "x=x==1 and " + answer + " or 1 return x") + " end,";
            } else {
                out += event + "=" + (chance(50) ? function() : value()) + ",";
            }
        }
        return out + "}";
    }
    std::string table() {
        std::string out = "{";
        const auto count = below(6);
        for (std::uint64_t i = 0; i < count; ++i) {
            switch (below(4)) {
                case 0:
                    out += "[" + value() + "]=" + value() + ",";
                    break;
                case 1:
                    out += name() + "=" + value() + ",";
                    break;
                default:
                    out += value() + ",";
            }
        }
        if (chance(15))
            out += "table.unpack({},1," + number() + ")";
        return out + "}";
    }
    std::string function() {
        const bool dots = chance(40);
        const std::string rest = dots ? pick({"...", "a,...", "...w", "a,b,...w"}) : pick({"", "a", "a,b", "a,b,c"});
        ++depth;
        std::string out = "function(" + rest + ") " + block(3);
        if (chance(60))
            out += " return " + (dots && chance(50) ? pick({"...", "...", "w", "w.n"})
                                                    : value() + (chance(30) ? "," + value() : ""));
        --depth;
        return out + " end";
    }
    std::string call() {
        std::string callee = chance(75) ? library() : name();
        std::string out =
            chance(15) ? "(" + value() + "):" + pick({"rep", "gsub", "find", "upper", "format", "sub", "byte", "x"})
                       : callee;
        out += "(";
        const auto count = below(5);
        for (std::uint64_t i = 0; i < count; ++i)
            out += (i != 0 ? "," : "") + value();
        return out + ")";
    }
    std::string value() {
        if (++depth > 7) {
            --depth;
            return chance(50) ? name() : number();
        }
        std::string out;
        switch (below(16)) {
            case 0:
            case 1:
                out = number();
                break;
            case 2:
            case 3:
                out = text();
                break;
            case 4:
            case 5:
            case 6:
                out = name();
                break;
            case 7:
                out = table();
                break;
            case 8:
                out = function();
                break;
            case 9:
                out = "setmetatable(" + table() + "," + metatable() + ")";
                break;
            case 10:
                out = "(" + value() +
                      pick({" + ", " - ", "*", "/", "//", "%", "^", " .. ", "<", "<=", "==", "~=", "&", "|", "~", "<<",
                            ">>", " and ", " or "}) +
                      value() + ")";
                break;
            case 11:
                out = "(" + pick({"-", "not ", "#", "~"}) + value() + ")";
                break;
            case 12:
                out = name() + "[" + value() + "]";
                break;
            case 13:
                out = pick({"nil", "true", "false", "_G", "_ENV", "string", "table"});
                break;
            default:
                out = call();
        }
        --depth;
        return out;
    }
    std::string statement() {
        if (++depth > 7) {
            --depth;
            return name() + "=" + number() + " ";
        }
        std::string out;
        switch (below(24)) {
            case 16:
                out = "t['k'.." + pick({"1", "2", "3", "i or 4", "#u"}) + "]=" + pick({"nil", "nil", "1", "{}", "'v'"});
                break;
            case 17:
                out = "e=next(t,'k'.." + pick({"1", "2", "3", "4"}) + ")";
                break;
            case 18:
                out = "for k in pairs(t) do t[k]=" + pick({"nil", "nil", "1"}) + " local x={} " + block(1) + " end";
                break;
            case 19:
                out = "for i=1," + pick({"50", "500", "5000"}) + " do local x=" +
                      pick({"{}", "{i}", "'q'..i", "i..'zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz'",
                            "function() return x end"}) +
                      " end";
                break;
            case 20:
                out = "for i=1," + pick({"100", "2000", "1e6"}) +
                      " do u[#u+1]=" + pick({"{}", "i..''", "string.rep('x',i%3000)", "function() return i end"}) +
                      " end";
                break;
            case 21:
                out = "do local z<close> = setmetatable({},{__close=" +
                      pick({"string.upper", "pcall", "tostring", "print", "error", "table.concat", "g", "string.rep",
                            "next"}) +
                      "}) " + block(2) + " end";
                break;
            case 22:
                out = "s=" + pick({"s..s", "s:rep(3)", "s:sub(2)", "s:gsub('.','%0%0')", "s:upper()",
                                   "('x'):rep(60000)", "s..t.k1"});
                break;
            case 23:
                out = "table.sort(" + name() + "," + function() + ")";
                break;
            case 0:
            case 1:
            case 2:
                out = name() + "=" + value();
                break;
            case 3:
                out = name() + "[" + value() + "]=" + value();
                break;
            case 4:
            case 5:
            case 6:
                out = "pcall(function() " + block(3) + " end)";
                break;
            case 7:
                out = "for i=" + number() + "," + number() + "," + number() + " do " + block(2) + " end";
                break;
            case 8:
                out = "for i=1," + pick({"3", "20", "300"}) + " do " + block(3) + " end";
                break;
            case 9:
                out = "for k,v in " + pick({"pairs(", "ipairs(", "next,(", "utf8.codes(", "string.gmatch(s,"}) +
                      value() + ") do " + block(2) + " end";
                break;
            case 10:
                out = "do local z<close> = setmetatable({}," + metatable() + ") " + block(2) + " end";
                break;
            case 11:
                out = "xpcall(" + function() + "," + function() + ")";
                break;
            case 12:
                out = "if " + value() + " then " + block(2) + " else " + block(2) + " end";
                break;
            case 13:
                out = "local " + (chance(80) ? name() : std::string("q<const> ")) + "=" + value();
                break;
            case 14:
                out = "do local n=0 while n<" + pick({"5", "200", "1e9"}) + " do n=n+1 " + block(2) + " end end";
                break;
            default:
                out = "local _=" + call();
        }
        --depth;
        return out + " ";
    }
    std::string block(std::uint64_t most) {
        std::string out;
        const auto count = 1 + below(most);
        for (std::uint64_t i = 0; i < count; ++i)
            out += statement();
        return out;
    }
    std::string script() {
        std::string out =
            "local a,b,c,d,e,f,s=1,'b',{},3.5,nil,print,'some text (a(b)c) 123' t={1,2,3} u={} g=function(...) return "
            "... end ";
        const auto count = 2 + below(12);
        for (std::uint64_t i = 0; i < count; ++i)
            out += chance(92) ? "pcall(function() " + statement() + "end) " : statement();
        if (chance(50))
            out += "on('turn_end', function(e) " + block(4) + " end) ";
        if (chance(3) && out.size() > 10) {  // broken text for the compiler
            for (int i = 0; i < 3; ++i)
                out[below(out.size())] = static_cast<char>(33 + below(90));
        }
        return out;
    }
};

struct Outcome {
    EngineResult result;
    std::vector<Command> commands;
    bool thrown = false;
};

// One event as the host does it.
Outcome run(ScriptEngine& engine, const std::string& text, const Limits& limits) {
    Outcome out;
    openmoo2::scripting::test::FakeCampaign campaign;
    ApiSession session(campaign);
    const EventInfo event{.event = Event::turn_end, .turn = 7};
    try {
        review::armed = true;
        out.result = engine.run(text, event, session, limits);
    } catch (const std::exception&) {
        out.thrown = true;  // the host catches it too
    }
    review::armed = false;
    out.commands = session.commands();
    return out;
}

std::string read_file(const char* name) {
    std::ifstream in(name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Every allocation fails once alone, then it and all later ones.
int fail_each(ScriptEngine& engine, const char* name) {
    const std::string text = read_file(name);
    Limits limits;
    limits.instructions = 100'000;
    review::fail_at = 0;
    review::allocations = 0;
    const Outcome plain = run(engine, text, limits);
    const std::uint64_t total = review::allocations;
    int thrown = 0;
    int faults = 0;
    const std::uint64_t step = total > 6000 ? total / 6000 : 1;
    for (const bool on : {false, true}) {
        for (std::uint64_t at = 1; at <= total; at += at < 1500 ? 1 : step) {
            review::allocations = 0;
            review::fail_at = at;
            review::fail_on = on;
            const Outcome out = run(engine, text, limits);
            thrown += out.thrown ? 1 : 0;
            faults += out.result.fault != Fault::none ? 1 : 0;
        }
    }
    review::fail_at = 0;
    std::printf("%s: %s, %llu allocations, %d ended as a fault, %d as an exception for the host\n", name,
                std::string(to_string(plain.result.fault)).c_str(), static_cast<unsigned long long>(total), faults,
                thrown);
    return 0;
}

// The host plays two turns with many events twice: in one go, and saved and loaded before every event.
bool same_after_loading(ScriptEngine& engine, std::uint64_t seed, const std::string& script) {
    const std::string text = script + R"lua(
        on('battle_round', function(e) act.add('c' .. e.round % 3, e.round) act.message('m.a')
            for i = 1, e.round * 1000 do end end))lua";
    Limits limits;
    limits.instructions = 100'000;
    limits.instructions_per_turn = 500'000;
    std::string story[2];  // NOLINT(*-avoid-c-arrays)
    for (int way = 0; way < 2; ++way) {
        openmoo2::scripting::test::FakeCampaign campaign;
        ScriptHost host;
        if (!host.start(openmoo2::GameMode::remake, text, engine, limits).empty())
            return true;
        host.restore({.turn = 4, .instructions = seed * 7919 % 500'000});
        for (int turn = 4; turn < 6; ++turn) {
            for (int round = 0; round < 8; ++round) {
                if (way == 1) {
                    const ScriptState saved = host.state();
                    (void)host.start(openmoo2::GameMode::remake, text, engine, limits);
                    host.restore(saved);
                }
                host.notify({.event = round == 7 ? Event::turn_end : Event::battle_round,
                             .turn = turn,
                             .place = "p",
                             .round = round},
                            campaign);
            }
            const ScriptState& state = host.state();
            story[way] += std::to_string(state.instructions) + " " + std::to_string(state.messages) + " " +
                          std::to_string(state.commands) + (state.stop ? describe(*state.stop) : "") + ";";
        }
        for (const Command& command : campaign.applied)
            story[way] += std::to_string(static_cast<int>(command.function)) + ",";
    }
    return story[0] == story[1];
}

}  // namespace

int main(int argc, char** argv) {
    const auto engine = make_lua_engine();
    if (argc > 2 && std::string(argv[1]) == "--alloc") {
        for (int i = 2; i < argc; ++i)
            fail_each(*engine, argv[i]);
        return 0;
    }
    if (argc > 2 && std::string(argv[1]) == "--script") {
        std::puts(Generator(std::strtoull(argv[2], nullptr, 10)).script().c_str());
        return 0;
    }
    if (argc > 2 && std::string(argv[1]) == "--short") {
        const std::string text = read_file(argv[2]);
        const Outcome plain = run(*engine, text, Limits{});
        review::allocations = 0;
        (void)run(*engine, text, Limits{});
        const std::uint64_t total = review::allocations;
        int other = 0;
        int ended = 0;
        for (std::uint64_t at = 1; at <= 2 * total; ++at) {  // first one request, then two in a row
            review::fail_two = at > total;
            review::allocations = 0;
            review::fail_at = (at - 1) % total + 1;
            const Outcome out = run(*engine, text, Limits{});
            ended += out.thrown || out.result.fault != Fault::none ? 1 : 0;
            other += !out.thrown && out.result.fault == Fault::none && out.commands != plain.commands ? 1 : 0;
        }
        std::printf("2 * %llu requests: %d ended, %d went on with other orders\n",
                    static_cast<unsigned long long>(total), ended, other);
        return other != 0 ? 1 : 0;
    }
    if (argc > 2 && std::string(argv[1]) == "--run") {
        const Outcome out = run(*engine, read_file(argv[2]), Limits{});
        std::printf("%s, %llu instructions, %s\n", std::string(to_string(out.result.fault)).c_str(),
                    static_cast<unsigned long long>(out.result.instructions), out.result.message.c_str());
        return 0;
    }
    if (argc > 2 && std::string(argv[1]) == "--twice") {
        // The same script many times: names the first request of memory that differs.
        const std::string text = read_file(argv[2]);
        std::vector<std::size_t> before;
        std::uint64_t instructions = 0;
        std::vector<void*> holes;
        for (int i = 0; i < 40; ++i) {
            std::vector<std::size_t> now;
            now.reserve(1'000'000);
            review::sizes = &now;
            const Outcome out = run(*engine, text, Limits{});
            review::sizes = nullptr;
            if (i != 0 && out.result.instructions != instructions) {
                std::size_t at = 0;
                while (at < now.size() && at < before.size() && now[at] == before[at])
                    ++at;
                std::printf(
                    "run %d: %llu instructions, before %llu; requests %zu and %zu, first difference at %zu: %zu and "
                    "%zu bytes\n",
                    i, static_cast<unsigned long long>(out.result.instructions),
                    static_cast<unsigned long long>(instructions), now.size(), before.size(), at,
                    at < now.size() ? now[at] : 0, at < before.size() ? before[at] : 0);
            }
            instructions = out.result.instructions;
            before = now;
            holes.push_back(std::malloc(static_cast<std::size_t>(i) * 104 + 40));  // moves the later addresses
        }
        std::printf("last: %llu instructions, %s\n", static_cast<unsigned long long>(instructions),
                    read_file(argv[2]).substr(0, 60).c_str());
        for (void* hole : holes)
            std::free(hole);
        return 0;
    }
    if (argc < 4)
        return 2;
    const std::uint64_t first = std::strtoull(argv[1], nullptr, 10);
    const double seconds = std::strtod(argv[2], nullptr);
    const auto begin = std::chrono::steady_clock::now();
    std::uint64_t counts[4]{};
    std::uint64_t seed = first;
    std::uint64_t different = 0;
    double worst = 0;
    std::uint64_t worst_seed = 0;
    for (; std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < seconds; ++seed) {
        Generator generator(seed);
        const std::string text = generator.script();
        if (text.size() > kMaxScriptBytes)
            continue;
        {
            std::ofstream(argv[3], std::ios::binary | std::ios::trunc) << "-- seed " << seed << "\n" << text;
        }
        Limits limits;
        limits.instructions = generator.chance(15) ? 1 + generator.below(6'000)
                                                   : 10'000 + generator.below(generator.chance(20) ? 400'000 : 40'000);
        if (generator.chance(40))
            limits.memory = 50'000 + generator.below(400'000);
        if (generator.chance(20))
            limits.string_length = 40 + generator.below(3000);
        alarm(120);
        if (argc > 4)
            std::fprintf(stderr, "seed %llu, instructions %llu, memory %zu, text %zu\n",
                         static_cast<unsigned long long>(seed), static_cast<unsigned long long>(limits.instructions),
                         limits.memory, limits.string_length);
        review::fail_at = 0;
        review::allocations = 0;
        const auto start = std::chrono::steady_clock::now();
        const Outcome one = run(*engine, text, limits);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const std::uint64_t total = review::allocations;
        const Outcome two = run(*engine, text, limits);
        if (argc > 4)
            std::fprintf(stderr, "end: %s\n", one.result.message.c_str());
        ++counts[static_cast<std::size_t>(one.result.fault)];
        if (one.result.fault != two.result.fault || one.result.instructions != two.result.instructions ||
            one.result.message != two.result.message || one.commands != two.commands) {
            ++different;
            std::printf("DIFFERENT RESULT seed %llu: %d %llu %s / %d %llu %s\n", static_cast<unsigned long long>(seed),
                        static_cast<int>(one.result.fault), static_cast<unsigned long long>(one.result.instructions),
                        one.result.message.c_str(), static_cast<int>(two.result.fault),
                        static_cast<unsigned long long>(two.result.instructions), two.result.message.c_str());
            std::fflush(stdout);
        }
        const double per = took / static_cast<double>(one.result.instructions + 5000);
        if (per > worst) {
            worst = per;
            worst_seed = seed;
        }
        const bool refuse = generator.chance(50);
        for (int i = 0; i < 2 && total != 0 && refuse; ++i) {  // memory of the system runs out somewhere
            review::allocations = 0;
            review::fail_at = 1 + generator.below(total);
            review::fail_on = i == 1;
            review::fail_two = !review::fail_on && generator.chance(50);
            if (argc > 4)
                std::fprintf(stderr, "seed %llu, instructions %llu, memory %zu, text %zu, refused request %llu%s\n",
                             static_cast<unsigned long long>(seed),
                             static_cast<unsigned long long>(limits.instructions), limits.memory, limits.string_length,
                             static_cast<unsigned long long>(review::fail_at),
                             review::fail_on ? " and all after it" : "");
            const Outcome short_of_memory = run(*engine, text, limits);
            // It ends, or it goes on as if nothing had happened.
            if (!short_of_memory.thrown && short_of_memory.result.fault == Fault::none &&
                short_of_memory.commands != one.commands) {
                ++different;
                std::printf("DIFFERENT ORDERS without memory, seed %llu, request %llu\n",
                            static_cast<unsigned long long>(seed), static_cast<unsigned long long>(review::fail_at));
            }
        }
        review::fail_at = 0;
        review::fail_two = false;
        if (generator.chance(20) && !same_after_loading(*engine, seed, text)) {
            ++different;
            std::printf("DIFFERENT AFTER LOADING seed %llu\n", static_cast<unsigned long long>(seed));
        }
    }
    std::printf(
        "seeds %llu to %llu: %llu fine, %llu errors, %llu instructions, %llu memory; %llu different; slowest %.0f ns "
        "per instruction (seed %llu)\n",
        static_cast<unsigned long long>(first), static_cast<unsigned long long>(seed),
        static_cast<unsigned long long>(counts[0]), static_cast<unsigned long long>(counts[1]),
        static_cast<unsigned long long>(counts[2]), static_cast<unsigned long long>(counts[3]),
        static_cast<unsigned long long>(different), worst * 1e9, static_cast<unsigned long long>(worst_seed));
    return different != 0 ? 1 : 0;
}
