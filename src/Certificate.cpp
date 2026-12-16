#include "Certificate.h"
#include <ctime>
#include <stdexcept>
#include <cctype>
#include <cstdlib>

namespace {
bool leapYear(int year) {
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

void validateText(const std::string& value, const char* name) {
    if (value.empty() || value.size() > MaxCertificateTextBytes ||
        value.find_first_of("\r\n\t") != std::string::npos || value.find('\0') != std::string::npos)
        throw std::runtime_error(std::string(name) + ": 1–128 байт, без управляющих символов");
}
}

bool validDate(const std::string& s) {
    if (s.size() != IsoDateBytes || s[4] != '-' || s[7] != '-') return false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i != 4 && i != 7 && !std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    int y = std::stoi(s.substr(0, 4));
    int m = std::stoi(s.substr(5, 2));
    int d = std::stoi(s.substr(8, 2));
    if (y < 1 || m < 1 || m > 12) return false;
    int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (leapYear(y)) lengths[1] = 29;
    return d >= 1 && d <= lengths[m - 1];
}

std::string today() {
    std::time_t now = std::time(nullptr);
    std::tm* local = std::localtime(&now);
    if (!local) throw std::runtime_error("Не удалось определить текущую дату");
    char buffer[11];
    if (!std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", local)) throw std::runtime_error("Ошибка даты");
    return buffer;
}

static int ordinal(const std::string& s) {
    int y = std::stoi(s.substr(0, 4));
    int m = std::stoi(s.substr(5, 2));
    int d = std::stoi(s.substr(8, 2));
    int prior = y - 1;
    int offsets[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    return prior * 365 + prior / 4 - prior / 100 + prior / 400 + offsets[m - 1] + d
        + (m > 2 && leapYear(y));
}

int daysBetween(const std::string& first, const std::string& second) {
    return ordinal(second) - ordinal(first);
}

void validate(const Certificate& r) {
    if (r.serialNumber.empty() || r.serialNumber.size() > MaxSerialDigits) throw std::runtime_error("Серийный номер: от 1 до 64 символов HEX");
    for (char ch : r.serialNumber) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F'))) throw std::runtime_error("Серийный номер: только 0–9, A–F");
    }
    if (r.serialNumber.size() > 1 && r.serialNumber[0] == '0') throw std::runtime_error("Серийный номер: без ведущих нулей");
    if (r.serialNumber == "0") throw std::runtime_error("Серийный номер должен быть положительным");
    validateText(r.owner, "Владелец");
    validateText(r.issuer, "Издатель");
    validateText(r.purpose, "Назначение");
    if (!validDate(r.issueDate)) throw std::runtime_error("Дата выдачи: неверная дата");
    if (!validDate(r.expirationDate) || r.expirationDate < r.issueDate) throw std::runtime_error("Дата окончания: неверная дата или раньше даты выдачи");
}

std::string status(const Certificate& r, const std::string& date) {
    if (r.revoked) return "Отозванный";
    if (date < r.issueDate) return "Ещё не действующий";
    if (date > r.expirationDate) return "Истёкший";
    return "Действующий";
}

bool sameKey(const Certificate& a, const Certificate& b) {
    return a.serialNumber == b.serialNumber && a.issuer == b.issuer;
}
