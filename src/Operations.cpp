#include "Operations.h"
#include "Storage.h"
#include "Menu.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <set>
#include <utility>

enum class CertificateField {
    Done, SerialNumber, Owner, Issuer, IssueDate, ExpirationDate, Purpose, State
};

enum class SortDirection { Ascending = 1, Descending };
enum class StatusFilter { Active = 1, Expired, Revoked, Future };

static void print(const Certificate& r, const std::string& date) {
    std::cout << r.serialNumber << " | " << r.owner << " | " << r.issuer << " | "
              << r.issueDate << " | " << r.expirationDate << " | " << r.purpose << " | "
              << status(r, date) << '\n';
}

static void heading() {
    std::cout << "Номер | Владелец | Издатель | Выдан | Окончание | Назначение | Статус\n";
}

static Certificate readRecord() {
    Certificate r;
    r.serialNumber = input("Серийный номер (HEX, без ведущих нулей): ");
    r.owner = input("Владелец (1–128 байт): ");
    r.issuer = input("Издатель (1–128 байт): ");
    r.issueDate = input("Дата выдачи (ГГГГ-ММ-ДД): ");
    r.expirationDate = input("Дата окончания (ГГГГ-ММ-ДД): ");
    r.purpose = input("Назначение (1–128 байт): ");
    r.revoked = confirm("Сертификат отозван?");
    validate(r);
    return r;
}

static bool readValid(Certificate& r) {
    while (std::cin) {
        try {
            r = readRecord();
            return true;
        } catch (const std::exception& error) {
            if (!std::cin) throw;
            std::cout << "Ошибка: " << error.what() << '\n';
            if (!confirm("Повторить ввод записи?")) return false;
        }
    }
    return false;
}

static Certificate choose() {
    Certificate key{};
    key.serialNumber = input("Серийный номер: ");
    key.issuer = input("Издатель: ");
    Certificate found{};
    bool present = false;
    scan(mainFile, [&](const Certificate& r) {
        if (sameKey(key, r)) {
            if (present) throw std::runtime_error("Дублирующийся идентификатор в файле");
            found = r;
            present = true;
        }
    });
    if (!present) throw std::runtime_error("Запись не найдена");
    heading();
    print(found, today());
    return found;
}

void createFile() {
    if (exists(mainFile)) {
        scan(mainFile, [](const Certificate&) {});
        if (!confirm("Исходный файл существует. Заменить его?")) {
            std::cout << "Операция отменена\n";
            return;
        }
    }
    Writer writer(mainFile);
    std::set<std::pair<std::string, std::string>> keys;
    while (confirm("Ввести запись?")) {
        Certificate r;
        if (!readValid(r)) {
            std::cout << "Операция отменена\n";
            return;
        }
        if (!keys.insert({r.issuer, r.serialNumber}).second) {
            std::cout << "Ошибка: идентификатор уже существует\n";
            if (confirm("Повторить ввод записи?")) continue;
            std::cout << "Операция отменена\n";
            return;
        }
        writer.put(r);
    }
    writer.commit();
    std::cout << "Исходный файл создан\n";
}

void view(const std::string& path) {
    Reader reader(path);
    Certificate r;
    std::string date = today();
    if (!reader.next(r)) {
        std::cout << "Файл пуст\n";
        return;
    }
    heading();
    do { print(r, date); } while (reader.next(r));
}

void addRecord() {
    Certificate record;
    if (!readValid(record)) {
        std::cout << "Операция отменена\n";
        return;
    }
    Reader reader(mainFile);
    Writer writer(mainFile);
    Certificate current;
    while (reader.next(current)) {
        if (sameKey(current, record)) throw std::runtime_error("Идентификатор уже существует");
        writer.put(current);
    }
    writer.put(record);
    writer.commit();
    std::cout << "Запись добавлена\n";
}

static void replaceRecord(const Certificate& old, const Certificate* replacement) {
    Reader reader(mainFile);
    Writer writer(mainFile);
    Certificate r;
    // Последовательное копирование сохраняет записи без загрузки массива в память.
    while (reader.next(r)) {
        if (sameKey(r, old)) {
            if (replacement) writer.put(*replacement);
        } else {
            if (replacement && sameKey(r, *replacement)) throw std::runtime_error("Идентификатор уже существует");
            writer.put(r);
        }
    }
    writer.commit();
}

void editRecord() {
    Certificate old = choose();
    Certificate r = old;
    while (true) {
        std::string field = input("1 — номер, 2 — владелец, 3 — издатель, 4 — выдача, 5 — окончание, 6 — назначение, 7 — отзыв, 0 — готово: ");
        auto selectedField = static_cast<CertificateField>(readChoice(field, 7));
        if (selectedField == CertificateField::Done) break;
        switch (selectedField) {
        case CertificateField::SerialNumber: r.serialNumber = input("Новый номер (HEX): "); break;
        case CertificateField::Owner: r.owner = input("Новый владелец: "); break;
        case CertificateField::Issuer: r.issuer = input("Новый издатель: "); break;
        case CertificateField::IssueDate: r.issueDate = input("Новая дата выдачи (ГГГГ-ММ-ДД): "); break;
        case CertificateField::ExpirationDate: r.expirationDate = input("Новая дата окончания (ГГГГ-ММ-ДД): "); break;
        case CertificateField::Purpose: r.purpose = input("Новое назначение: "); break;
        case CertificateField::State: r.revoked = confirm("Сертификат отозван?"); break;
        default: std::cout << "Неизвестное поле\n"; break;
        }
    }
    try {
        validate(r);
    } catch (const std::exception& error) {
        std::cout << "Ошибка: " << error.what() << '\n';
        std::cout << "Операция отменена; повторите изменение через меню\n";
        return;
    }
    print(r, today());
    if (!confirm("Сохранить изменения?")) {
        std::cout << "Операция отменена\n";
        return;
    }
    replaceRecord(old, &r);
    std::cout << "Запись изменена\n";
}

void deleteRecord() {
    Certificate r = choose();
    if (!confirm("Удалить запись?")) {
        std::cout << "Операция отменена\n";
        return;
    }
    replaceRecord(r, nullptr);
    std::cout << "Запись удалена\n";
}

static std::string ownerKey() {
    std::string key = input("Имя пользователя (точное совпадение): ");
    if (key.empty() || key.size() > 128) throw std::runtime_error("Недопустимое имя пользователя");
    return key;
}

void searchRecords() {
    std::string key = ownerKey();
    std::string date = today();
    bool found = false;
    scan(mainFile, [&](const Certificate& r) {
        if (r.owner == key) {
            if (!found) heading();
            print(r, date);
            found = true;
        }
    });
    if (!found) std::cout << "Совпадений нет\n";
}

static std::string fieldValue(const Certificate& r, CertificateField field, const std::string& date) {
    switch (field) {
        case CertificateField::SerialNumber: return std::string(64 - r.serialNumber.size(), '0') + r.serialNumber;
        case CertificateField::Owner: return r.owner;
        case CertificateField::Issuer: return r.issuer;
        case CertificateField::IssueDate: return r.issueDate;
        case CertificateField::ExpirationDate: return r.expirationDate;
        case CertificateField::Purpose: return r.purpose;
        case CertificateField::State: return status(r, date);
        default: throw std::runtime_error("Неверное поле");
    }
}

void sortRecords() {
    std::string choice = input("Поле: 1 — номер, 2 — владелец, 3 — издатель, 4 — выдача, 5 — окончание, 6 — назначение, 7 — статус: ");
    if (choice.size() != 1 || choice[0] < '1' || choice[0] > '7') throw std::runtime_error("Неверное поле");
    auto field = static_cast<CertificateField>(readChoice(choice, 7));
    std::string direction = input("Направление (1 — возрастание, 2 — убывание): ");
    int directionValue = readChoice(direction, 2);
    if (directionValue < 1) throw std::runtime_error("Неверное направление");
    auto selectedDirection = static_cast<SortDirection>(directionValue);
    std::vector<Certificate> records;
    scan(mainFile, [&](const Certificate& r) { records.push_back(r); });
    std::string date = today();
    std::stable_sort(records.begin(), records.end(), [&](const Certificate& a, const Certificate& b) {
        return selectedDirection == SortDirection::Ascending ? fieldValue(a, field, date) < fieldValue(b, field, date)
                                : fieldValue(a, field, date) > fieldValue(b, field, date);
    });
    if (records.empty()) std::cout << "Файл пуст\n";
    else {
        heading();
        for (const Certificate& r : records) print(r, date);
    }
}

void filterRecords() {
    std::string choice = input("Статус (1 — действующий, 2 — истёкший, 3 — отозванный, 4 — ещё не действующий): ");
    if (choice.size() != 1 || choice[0] < '1' || choice[0] > '4') throw std::runtime_error("Неверное условие");
    auto selectedStatus = static_cast<StatusFilter>(readChoice(choice, 4));
    std::string requiredStatus;
    switch (selectedStatus) {
        case StatusFilter::Active: requiredStatus = "Действующий"; break;
        case StatusFilter::Expired: requiredStatus = "Истёкший"; break;
        case StatusFilter::Revoked: requiredStatus = "Отозванный"; break;
        case StatusFilter::Future: requiredStatus = "Ещё не действующий"; break;
    }
    std::string date = today();
    bool found = false;
    scan(mainFile, [&](const Certificate& r) {
        if (status(r, date) == requiredStatus) {
            if (!found) heading();
            print(r, date);
            found = true;
        }
    });
    if (!found) std::cout << "Совпадений нет\n";
}

void exportInvalid() {
    Reader reader(mainFile);
    Writer writer(secondFile);
    Certificate r;
    std::string date = today();
    size_t count = 0;
    while (reader.next(r)) {
        if (r.revoked || r.expirationDate < date) {
            writer.put(r);
            ++count;
        }
    }
    writer.commit();
    std::cout << "Второй файл сформирован. Записей: " << count << '\n';
}

void analyzeOwner() {
    std::string key = ownerKey();
    std::string date = today();
    size_t total = 0, active = 0, expired = 0, revoked = 0, future = 0, soon = 0;
    Certificate nearest{};
    bool hasNearest = false;
    scan(mainFile, [&](const Certificate& r) {
        if (r.owner != key) return;
        ++total;
        if (r.revoked) ++revoked;
        else if (date < r.issueDate) ++future;
        else if (date > r.expirationDate) ++expired;
        else {
            ++active;
            if (daysBetween(date, r.expirationDate) <= 30) ++soon;
            if (!hasNearest || r.expirationDate < nearest.expirationDate) {
                nearest = r;
                hasNearest = true;
            }
        }
    });
    if (!total) {
        std::cout << "Совпадений нет\n";
        return;
    }
    std::cout << "Пользователь: " << key << "\nДата контроля: " << date
              << "\nВсего сертификатов: " << total << "\nДействующих: " << active
              << "\nИстёкших: " << expired << "\nОтозванных: " << revoked
              << "\nЕщё не действующих: " << future << "\nИстекающих в ближайшие 30 дней: " << soon << '\n';
    if (hasNearest) std::cout << "Ближайшее окончание: " << nearest.serialNumber << " | " << nearest.issuer
                             << " | " << nearest.expirationDate << " | осталось дней: " << daysBetween(date, nearest.expirationDate) << '\n';
    else std::cout << "Действующих сертификатов нет\n";
}
