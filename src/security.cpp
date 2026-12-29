#include "security.hpp"
#include "common.hpp"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <vector>
#include <stdexcept>

std::string admin_password() {
    auto password=read_file("/data/admin-password");
    while (!password.empty() && (password.back()=='\n' || password.back()=='\r')) password.pop_back();
    if (password.empty()) throw std::runtime_error("Mot de passe administrateur vide");
    return password;
}
static bool secure_equal(const std::string& a,const std::string& b) {
    return a.size()==b.size() && CRYPTO_memcmp(a.data(),b.data(),a.size())==0;
}
namespace {
std::string hex(const unsigned char* data,std::size_t size) {
    constexpr char digits[]="0123456789abcdef";
    std::string result; result.reserve(size*2);
    for (std::size_t i=0;i<size;i++) {
        result+=digits[data[i]>>4]; result+=digits[data[i]&15];
    }
    return result;
}
std::string derive(const std::string& password,const std::string& salt) {
    unsigned char result[32];
    if (PKCS5_PBKDF2_HMAC(password.data(),static_cast<int>(password.size()),
                         reinterpret_cast<const unsigned char*>(salt.data()),static_cast<int>(salt.size()),
                         600000,EVP_sha256(),sizeof(result),result)!=1)
        throw std::runtime_error("Dérivation du mot de passe impossible.");
    auto encoded=hex(result,sizeof(result));
    OPENSSL_cleanse(result,sizeof(result));
    return encoded;
}
}
std::string random_hex(std::size_t bytes) {
    if (bytes==0 || bytes>128) throw std::invalid_argument("Taille aléatoire invalide.");
    std::vector<unsigned char> data(bytes);
    if (RAND_bytes(data.data(),static_cast<int>(bytes))!=1) throw std::runtime_error("Génération aléatoire impossible.");
    return hex(data.data(),data.size());
}
std::string hash_password(const std::string& password) {
    if (password.size()<10 || password.size()>256)
        throw std::invalid_argument("Le mot de passe doit contenir de 10 à 256 octets.");
    auto salt=random_hex(16);
    return "v1$"+salt+"$"+derive(password,salt);
}
bool verify_password(const std::string& password,const std::string& hash) {
    if (password.size()>256 || hash.size()!=100 || hash.substr(0,3)!="v1$" || hash[35]!='$') return false;
    return secure_equal(derive(password,hash.substr(3,32)),hash.substr(36));
}
