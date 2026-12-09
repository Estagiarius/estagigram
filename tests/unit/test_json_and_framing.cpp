#include "estagigram/core/IpcFraming.hpp"
#include "estagigram/core/Json.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include <sys/stat.h>

using namespace estagigram::core;

int main() {
    // 1. JSON round-trip com UTF-8, escapamento e tipos aninhados
    Json root = Json::object();
    root["app"] = "Estagigram";
    root["count"] = static_cast<std::int64_t>(42);
    root["ok"] = true;
    root["msg"] = "Linha 1\n\"Aspas\" & acento: áéíóú 🚀";
    Json arr = Json::array();
    arr.pushBack(10);
    arr.pushBack("abc");
    root["items"] = std::move(arr);

    std::string dumped = root.dump();
    std::string err;
    auto parsed = Json::parse(dumped, &err);
    assert(parsed.has_value() && err.empty());
    assert(parsed->getString("app") == "Estagigram");
    assert(parsed->getInt("count") == 42);
    assert(parsed->getBool("ok") == true);
    assert(parsed->getString("msg") == "Linha 1\n\"Aspas\" & acento: áéíóú 🚀");
    assert(parsed->get("items").asArray().size() == 2);

    // 2. JSON invalido deve retornar nullopt sem excecoes
    assert(!Json::parse("{broken").has_value());
    assert(!Json::parse("{\"a\":1} extra").has_value());

    // 3. Framing uint32_be + rejeicao de quadros invalidos/excedentes (TC-UNIT-SEC-01)
    std::string f1 = IpcFraming::encodeFrame("{\"a\":1}");
    std::string f2 = IpcFraming::encodeFrame("{\"b\":2}");
    std::string stream = f1 + f2;
    std::string out;
    bool proto_err = false;
    assert(IpcFraming::tryPopFrame(stream, out, &proto_err) && out == "{\"a\":1}" && !proto_err);
    assert(IpcFraming::tryPopFrame(stream, out, &proto_err) && out == "{\"b\":2}" && !proto_err);
    assert(stream.empty());

    // Tamanho zero ou acima de kMaxFrameBytes deve sinalizar erro de protocolo
    std::string zero_hdr(4, '\0');
    assert(!IpcFraming::tryPopFrame(zero_hdr, out, &proto_err) && proto_err);

    std::string huge_hdr(4, '\x7F');
    assert(!IpcFraming::tryPopFrame(huge_hdr, out, &proto_err) && proto_err);

    // 4. Token 256-bit + gravacao atomica 0600 de engine.json
    std::string tok = IpcFraming::generateHexToken(32);
    assert(tok.size() == 64);

    auto tmp_dir = std::filesystem::temp_directory_path() / "estagigram_test_framing";
    std::filesystem::create_directories(tmp_dir);
    std::string desc_path = (tmp_dir / "engine.json").string();

    EngineDescriptor d;
    d.pid = 1234;
    d.host = "127.0.0.1";
    d.port = 51234;
    d.protocol_version = 1;
    d.token = tok;
    assert(IpcFraming::writeEngineDescriptorAtomic(desc_path, d));

    struct stat st {};
    assert(::stat(desc_path.c_str(), &st) == 0);
    assert((st.st_mode & 0777) == 0600);

    auto loaded = IpcFraming::readEngineDescriptor(desc_path);
    assert(loaded.has_value());
    assert(loaded->pid == 1234);
    assert(loaded->port == 51234);
    assert(loaded->token == tok);

    std::filesystem::remove_all(tmp_dir);
    std::printf("test_json_and_framing: OK\n");
    return 0;
}
