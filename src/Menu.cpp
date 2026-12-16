#include "Menu.h"
#include "Operations.h"
#include "Storage.h"
#include <iostream>
#include <stdexcept>

std::string input(const std::string& prompt) {
    std::cout << prompt;
    std::string value;
    if (!std::getline(std::cin, value)) throw std::runtime_error("Ввод завершён");
    return value;
}

bool confirm(const std::string& prompt) {
    while (true) {
        std::string answer = input(prompt + " (1 — да, 0 — нет): ");
        if (answer == "1") return true;
        if (answer == "0") return false;
        std::cout << "Введите 1 или 0\n";
    }
}

int readChoice(const std::string& value, int maximum) {
    if (value.empty() || value.size() > 2) return -1;
    int result = 0;
    for (char character : value) {
        if (character < '0' || character > '9') return -1;
        result = result * 10 + character - '0';
    }
    if (std::to_string(result) != value || result > maximum) return -1;
    return result;
}

void menu() {
    while (std::cin) {
        std::cout << "\n1. Создать исходный файл\n2. Просмотреть сертификаты\n"
                  << "3. Добавить сертификат\n4. Изменить сертификат\n5. Удалить сертификат\n"
                  << "6. Найти сертификаты пользователя\n7. Сортировать сертификаты\n8. Фильтровать сертификаты\n"
                  << "9. Сформировать файл истёкших и отозванных сертификатов\n10. Просмотреть второй файл\n"
                  << "11. Контроль сертификатов пользователя\n0. Завершить работу\n";
        try {
            auto command = static_cast<MenuCommand>(
                readChoice(input("Выберите операцию: "), 11));
            switch (command) {
                case MenuCommand::Exit: return;
                case MenuCommand::Create: createFile(); break;
                case MenuCommand::View: view(mainFile); break;
                case MenuCommand::Add: addRecord(); break;
                case MenuCommand::Edit: editRecord(); break;
                case MenuCommand::Delete: deleteRecord(); break;
                case MenuCommand::Search: searchRecords(); break;
                case MenuCommand::Sort: sortRecords(); break;
                case MenuCommand::Filter: filterRecords(); break;
                case MenuCommand::ExportInvalid: exportInvalid(); break;
                case MenuCommand::ViewInvalid: view(secondFile); break;
                case MenuCommand::AnalyzeOwner: analyzeOwner(); break;
                default: std::cout << "Неизвестная команда\n"; break;
            }
        } catch (const std::exception& error) {
            std::cout << "Ошибка: " << error.what() << '\n';
        }
    }
}
