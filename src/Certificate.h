#pragma once
#include <string>

inline constexpr std::size_t MaxSerialDigits = 64;
inline constexpr std::size_t MaxCertificateTextBytes = 128;
inline constexpr std::size_t IsoDateBytes = 10;

struct Certificate {
    std::string serialNumber;
    std::string owner;
    std::string issuer;
    std::string issueDate;
    std::string expirationDate;
    std::string purpose;
    bool revoked;
};

bool validDate(const std::string& date);
std::string today();
int daysBetween(const std::string& first, const std::string& second);
void validate(const Certificate& record);
std::string status(const Certificate& record, const std::string& date);
bool sameKey(const Certificate& a, const Certificate& b);
