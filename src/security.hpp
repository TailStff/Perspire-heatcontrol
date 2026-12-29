#pragma once
#include <cstddef>
#include <string>

std::string admin_password();
std::string random_hex(std::size_t bytes);
std::string hash_password(const std::string& password);
bool verify_password(const std::string& password,const std::string& hash);
