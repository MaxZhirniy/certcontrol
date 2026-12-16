#include "Registry.h"

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCommandLineParser>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <optional>
#include <sys/stat.h>

namespace {
const QString Title = "Учёт цифровых сертификатов";
const QString All = "Все статусы";

const char *Style = R"qss(
QWidget { color: #16233b; background: #edf2f9; }
QFrame#login, QFrame#login QLabel { background: white; }
QLabel[muted="true"] { color: #53617a; }
QLabel#error { color: #982b38; }
QPushButton { background: #e8edf7; border: 1px solid #d6deed; padding: 8px 12px; min-width: 90px; min-height: 16px; }
QPushButton:hover { background: #d9e3f6; }
QPushButton:focus { border-color: #8398b8; }
QPushButton:disabled { background: #e7ebf2; color: #7d8799; }
QPushButton[primary="true"] { background: #264ac5; border-color: #264ac5; color: white; }
QPushButton[primary="true"]:hover { background: #183899; }
QLineEdit, QComboBox { background: white; border: 1px solid #bac4d7; padding: 5px; }
QLineEdit:focus, QComboBox:focus { border-color: #6684bd; }
QComboBox { background: #e4e1da; }
QComboBox QAbstractItemView { background: white; selection-background-color: #dce6ff; selection-color: #16233b; }
QTabWidget::pane { border: 1px solid #d6deed; background: #edf2f9; }
QTabBar::tab { background: #e3eaf6; border: 1px solid #d6deed; padding: 7px 15px; }
QTabBar::tab:selected { background: white; color: #264ac5; }
QTableWidget { background: white; alternate-background-color: #f3f6fc; border: 1px solid #bac4d7;
               selection-background-color: #dce6ff; selection-color: #16233b; }
QTableWidget::item { padding: 0 5px; }
QHeaderView::section { background: #e4e1da; border: 1px solid #d6deed; padding: 5px; font-weight: bold; }
QScrollBar:vertical { width: 14px; background: #e8edf7; }
QScrollBar::handle:vertical { background: #d3d0c8; border: 1px solid #b2afa6; min-height: 20px; }
)qss";

QString friendly(const std::exception &exception)
{
    const auto *error = dynamic_cast<const DatabaseError *>(&exception);
    if (!error)
        return QString::fromUtf8(exception.what());
    static const QHash<QString, QString> messages = {
        {"28P01", "Неверный пароль. Проверьте раскладку и повторите ввод."},
        {"08001", "Не удалось подключиться к локальному реестру. Проверьте запуск сервера."},
        {"08003", "Сеанс закрыт. Войдите в программу."},
        {"08006", "Связь с реестром прервалась. Войдите повторно."},
        {"23505", "Такой серийный номер у этого издателя уже существует."},
        {"23514", "Запись нарушает условия целостности реестра."},
        {"40001", "Запись изменилась или была удалена в другом сеансе. "
                  "Закройте карточку и откройте её заново, чтобы увидеть актуальные данные."},
        {"42703", "Обновите схему локального реестра командой make db-upgrade."},
        {"55P03", "Реестр занят. Повторите действие."},
        {"57014", "Операция заняла слишком много времени. Уточните условия отбора."}
    };
    return messages.value(error->state, "Не удалось выполнить операцию с реестром. Обратитесь к администратору.");
}

void message(QWidget *parent, QMessageBox::Icon icon, const QString &title, const QString &text)
{
    QMessageBox box(icon, title, text, QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

QLabel *label(const QString &text, bool muted = false, int points = 0)
{
    auto *widget = new QLabel(text);
    widget->setTextFormat(Qt::PlainText);
    widget->setProperty("muted", muted);
    if (points) {
        auto font = widget->font();
        font.setPointSize(points);
        font.setBold(true);
        widget->setFont(font);
    }
    return widget;
}

QPushButton *button(const QString &text, bool primary = false)
{
    auto *widget = new QPushButton(text);
    widget->setProperty("primary", primary);
    widget->setAutoDefault(false);
    widget->setDefault(false);
    return widget;
}

constexpr bool isDateField(int field)
{
    return field == IssueDate || field == ExpirationDate;
}

QString displayField(const Row &row, int field)
{
    const auto &value = row.fields.at(field);
    return isDateField(field) ? QDate::fromString(value, Qt::ISODate).toString("dd.MM.yyyy") : value;
}

class EditorDialog : public QDialog {
public:
    using QDialog::QDialog;
protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            if (auto *control = qobject_cast<QAbstractButton *>(focusWidget()))
                control->click();
            event->accept();
            return;
        }
        QDialog::keyPressEvent(event);
    }
};

class RegistryTable : public QTableWidget {
public:
    using QTableWidget::QTableWidget;
    std::function<void()> activated;

    void sizeColumns()
    {
        static constexpr std::array<int, FieldCount + 1> minimum{36,130,135,108,108,150,119,130};
        auto widths = minimum;
        auto font = this->font();
        font.setBold(true);
        const QFontMetrics headings(font), values(this->font());
        for (int c = 0; c < columnCount(); ++c)
            widths[c] = std::max(widths[c], headings.horizontalAdvance(horizontalHeaderItem(c)->text()) + 24);
        for (const auto &status : Statuses)
            widths[Status + 1] = std::max(widths[Status + 1], values.horizontalAdvance(status) + 18);
        const bool compact = std::accumulate(widths.begin(), widths.end(), 0) > viewport()->width() - 6;
        int available = viewport()->width() - 6;
        for (int c = 0; c < columnCount(); ++c) {
            setColumnHidden(c, compact && (c == Issuer + 1 || c == IssueDate + 1 || c == Purpose + 1));
            if (!isColumnHidden(c))
                available -= widths[c];
        }
        available = std::max(0, available);
        for (int c = 0; c < columnCount(); ++c) {
            if (isColumnHidden(c))
                continue;
            int ideal = widths[c];
            for (int r = 0; r < rowCount(); ++r)
                if (auto *cell = item(r, c))
                    ideal = std::max(ideal, values.horizontalAdvance(cell->text()) + 18);
            const int increment = std::min(available, ideal - widths[c]);
            available -= increment;
            setColumnWidth(c, widths[c] + increment);
        }
        setColumnWidth(Owner + 1, columnWidth(Owner + 1) + available);
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QTableWidget::resizeEvent(event);
        sizeColumns();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && activated) {
            activated();
            return;
        }
        QTableWidget::keyPressEvent(event);
    }
};

struct Page : QWidget {
    explicit Page(bool report) { filters.report = report; }
    Filters filters;
    PageData data;
    QLineEdit *owner{};
    QComboBox *status{}, *sort{};
    QCheckBox *expiring{};
    QPushButton *edit{}, *next{}, *previous{};
    QLabel *count{};
    RegistryTable *table{};
};

class Window : public QWidget {
public:
    explicit Window(Registry &registry) : registry_(registry)
    {
        setWindowTitle(Title);
        resize(1240, 740);
        setMinimumSize(890, 630);
        layout_ = new QVBoxLayout(this);
        layout_->setContentsMargins(0, 0, 0, 0);
        login();
    }

private:
    void setScreen(QWidget *widget)
    {
        if (screen_) {
            layout_->removeWidget(screen_);
            screen_->hide();
            screen_->deleteLater();
        }
        screen_ = widget;
        layout_->addWidget(widget);
    }

    void positionLogin()
    {
        if (!loginBox_)
            return;
        auto *parent = loginBox_->parentWidget();
        loginBox_->adjustSize();
        loginBox_->move((parent->width() - loginBox_->width()) / 2,
                        qRound(parent->height() * .46) - loginBox_->height() / 2);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        positionLogin();
    }

    void login()
    {
        auto *screen = new QWidget;
        auto *box = new QFrame(screen);
        loginBox_ = box;
        box->setObjectName("login");
        box->setFixedWidth(500);
        auto *body = new QVBoxLayout(box);
        body->setContentsMargins(38, 32, 38, 32);
        body->setSpacing(0);
        body->addWidget(label("Реестр сертификатов", false, 16));
        body->addSpacing(8);
        body->addWidget(label("Введите пароль оператора реестра."));
        body->addSpacing(24);
        body->addWidget(label("Пароль"));
        body->addSpacing(5);
        auto *password = new QLineEdit;
        password->setEchoMode(QLineEdit::Password);
        body->addWidget(password);
        body->addSpacing(12);
        auto *notice = label("");
        notice->setObjectName("error");
        notice->setWordWrap(true);
        notice->setMinimumHeight(31);
        body->addWidget(notice);
        body->addSpacing(24);
        auto *submit = button("Войти", true);
        submit->setFixedWidth(118);
        body->addWidget(submit, 0, Qt::AlignLeft);
        const auto signIn = [this, password, notice] {
            if (lastError_.isValid() && lastError_.elapsed() < 1000)
                return;
            try {
                registry_.open(password->text());
                password->clear();
                showRegistry();
            } catch (const std::exception &error) {
                notice->setText(friendly(error));
                password->clear();
                lastError_.start();
                positionLogin();
                password->setFocus();
            }
        };
        connect(submit, &QPushButton::clicked, this, signIn);
        connect(password, &QLineEdit::returnPressed, this, signIn);
        setScreen(screen);
        layout_->activate();
        positionLogin();
        password->setFocus();
    }

    void showRegistry()
    {
        loginBox_ = nullptr;
        auto *screen = new QWidget;
        auto *body = new QVBoxLayout(screen);
        body->setContentsMargins(26, 19, 26, 19);
        body->setSpacing(0);
        auto *head = new QHBoxLayout;
        head->addWidget(label("Реестр сертификатов", false, 22));
        head->addStretch();
        auto *logout = button("Выйти");
        head->addWidget(logout);
        connect(logout, &QPushButton::clicked, this, [this] { registry_.close(); login(); });
        body->addLayout(head);
        body->addSpacing(4);
        body->addWidget(label("Поиск по владельцу, контроль сроков и выгрузка отчёта", true));
        body->addSpacing(22);
        auto *tabs = new QTabWidget;
        auto *registryPage = buildPage(false);
        tabs->addTab(registryPage, "Реестр");
        tabs->addTab(buildPage(true), "Отчёт");
        body->addWidget(tabs, 1);
        body->addSpacing(5);
        notice_ = label("", true);
        notice_->setMinimumHeight(22);
        body->addWidget(notice_);
        connect(tabs, &QTabWidget::currentChanged, this, [this, tabs](int index) {
            if (index >= 0) {
                auto *page = static_cast<Page *>(tabs->widget(index));
                reload(page);
            }
        });
        setScreen(screen);
        reload(registryPage);
    }

    Page *buildPage(bool report)
    {
        auto *p = new Page(report);
        auto *body = new QVBoxLayout(p);
        body->setContentsMargins(30, 19, 30, 19);
        body->setSpacing(13);
        if (report)
            body->addWidget(label("Истёкшие и отозванные сертификаты", true));
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);
        grid->setColumnStretch(0, 1);
        grid->addWidget(label("Владелец"), 0, 0);
        grid->addWidget(label("Статус"), 0, 1);
        grid->addWidget(label("Сортировка"), 0, 2);
        p->owner = new QLineEdit;
        p->status = new QComboBox;
        p->status->setFixedWidth(178);
        p->status->addItems(QStringList{All} + (report ? Statuses.mid(1, 2) : Statuses));
        p->sort = new QComboBox;
        p->sort->setFixedWidth(266);
        p->sort->addItems(Sorts);
        auto *apply = button("Применить");
        auto *reset = button("Сбросить");
        grid->addWidget(p->owner, 1, 0);
        grid->addWidget(p->status, 1, 1);
        grid->addWidget(p->sort, 1, 2);
        grid->addWidget(apply, 1, 3);
        grid->addWidget(reset, 1, 4);
        p->expiring = new QCheckBox("Окончание в ближайшие 30 дней", p);
        if (!report)
            grid->addWidget(p->expiring, 2, 0, 1, 2);
        else
            p->expiring->hide();

        const auto applyFilters = [this, p] {
            auto f = p->filters;
            f.owner = p->owner->text().trimmed();
            f.status = p->status->currentIndex() ? p->status->currentText() : QString{};
            f.sort = p->sort->currentIndex();
            f.expiring = p->expiring->isChecked();
            refresh(p, 0, f);
            syncFilters(p);
        };
        connect(apply, &QPushButton::clicked, this, applyFilters);
        connect(p->owner, &QLineEdit::returnPressed, this, applyFilters);
        connect(p->expiring, &QCheckBox::clicked, this, applyFilters);
        connect(reset, &QPushButton::clicked, this, [this, p] { resetPage(p); });
        body->addLayout(grid);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(7);
        p->edit = button(report ? "Просмотреть запись" : "Открыть запись");
        p->edit->setEnabled(false);
        connect(p->edit, &QPushButton::clicked, this, [this, p] { openRow(p); });
        if (report) {
            auto *csv = button("Экспорт в CSV", true);
            auto *json = button("Экспорт в JSON");
            connect(csv, &QPushButton::clicked, this, [this, p] { exportFile(p, true); });
            connect(json, &QPushButton::clicked, this, [this, p] { exportFile(p, false); });
            actions->addWidget(csv);
            actions->addWidget(json);
            actions->addStretch();
            actions->addWidget(p->edit);
        } else {
            auto *add = button("Добавить сертификат", true);
            auto *summary = button("Сводка владельца");
            auto *load = button("Импорт реестра");
            connect(add, &QPushButton::clicked, this, [this, p] { edit(p); });
            connect(summary, &QPushButton::clicked, this, [this, p] { showSummary(p); });
            connect(load, &QPushButton::clicked, this, [this, p] { importFile(p); });
            actions->addWidget(add);
            actions->addWidget(p->edit);
            actions->addWidget(summary);
            actions->addStretch();
            actions->addWidget(load);
        }
        body->addLayout(actions);
        p->table = new RegistryTable;
        p->table->setColumnCount(FieldCount + 1);
        p->table->setHorizontalHeaderLabels(QStringList{"№"} + Fields);
        p->table->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        p->table->horizontalHeader()->setMinimumSectionSize(24);
        p->table->horizontalHeader()->setFixedHeight(34);
        p->table->verticalHeader()->hide();
        p->table->verticalHeader()->setDefaultSectionSize(32);
        p->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        p->table->setSelectionBehavior(QAbstractItemView::SelectRows);
        p->table->setSelectionMode(QAbstractItemView::SingleSelection);
        p->table->setAlternatingRowColors(true);
        p->table->setShowGrid(false);
        p->table->setWordWrap(false);
        p->table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        p->table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        p->table->activated = [this, p] { openRow(p); };
        connect(p->table, &QTableWidget::itemSelectionChanged, this, [p] {
            p->edit->setEnabled(!p->table->selectedItems().isEmpty());
        });
        connect(p->table, &QTableWidget::cellDoubleClicked, this, [this, p](int, int) { openRow(p); });
        body->addWidget(p->table, 1);

        auto *navigation = new QHBoxLayout;
        navigation->setSpacing(7);
        p->count = label("", true);
        p->next = button("Далее");
        p->previous = button("Назад");
        navigation->addWidget(p->count);
        navigation->addStretch();
        navigation->addWidget(p->previous);
        navigation->addWidget(p->next);
        connect(p->previous, &QPushButton::clicked, this, [this, p] { reload(p, -1); });
        connect(p->next, &QPushButton::clicked, this, [this, p] { reload(p, 1); });
        body->addLayout(navigation);
        return p;
    }

    static void syncFilters(Page *p)
    {
        p->owner->setText(p->filters.owner);
        p->status->setCurrentText(p->filters.status.isEmpty() ? All : p->filters.status);
        p->sort->setCurrentIndex(p->filters.sort);
        p->expiring->setChecked(p->filters.expiring);
    }

    void resetPage(Page *p)
    {
        Filters f;
        f.report = p->filters.report;
        refresh(p, 0, f);
        syncFilters(p);
    }

    void reload(Page *p, int offset = 0)
    {
        refresh(p, p->data.index + offset, p->filters);
    }

    void refresh(Page *p, int index, const Filters &filters)
    {
        try {
            auto fresh = registry_.page(filters, index);
            p->filters = filters;
            p->data = std::move(fresh);
        } catch (const std::exception &error) {
            message(this, QMessageBox::Critical, "Реестр", friendly(error));
            return;
        }
        p->table->clearSelection();
        p->table->clearContents();
        p->table->setRowCount(p->data.rows.size());
        for (int r = 0; r < p->data.rows.size(); ++r) {
            const auto &row = p->data.rows.at(r);
            QColor color;
            if (row.fields[Status] == Statuses[1])
                color = QColor("#91551a");
            if (row.fields[Status] == Statuses[2])
                color = QColor("#982b38");
            const auto number = QString::number(qint64(p->data.index) * PageSize + r + 1);
            for (int c = 0; c <= FieldCount; ++c) {
                auto *item = new QTableWidgetItem(c == 0 ? number : displayField(row, c - 1));
                if (c == 0 || isDateField(c - 1))
                    item->setTextAlignment(Qt::AlignCenter);
                if (color.isValid())
                    item->setForeground(color);
                p->table->setItem(r, c, item);
            }
        }
        p->table->sizeColumns();
        const auto pages = std::max<qint64>(1, (p->data.count + PageSize - 1) / PageSize);
        p->count->setText(p->data.count
            ? QString("Записей: %1     Страница %2 из %3").arg(p->data.count).arg(p->data.index + 1).arg(pages)
            : p->filters.owner.isEmpty() && p->filters.status.isEmpty() && !p->filters.expiring
                ? "Нет записей" : "Совпадений нет");
        p->previous->setEnabled(p->data.index > 0);
        p->next->setEnabled(p->data.index + 1 < pages);
    }

    static int selected(Page *p)
    {
        const auto items = p->table->selectedItems();
        return items.isEmpty() ? -1 : items.first()->row();
    }

    void openRow(Page *p)
    {
        const int index = selected(p);
        if (index < 0)
            return;
        const auto row = p->data.rows.at(index);
        if (!p->filters.report) {
            edit(p, row);
            return;
        }
        QStringList details;
        for (int i = 0; i < FieldCount; ++i)
            details << Fields[i] + ": " + displayField(row, i);
        message(this, QMessageBox::Information, "Карточка сертификата", details.join('\n'));
    }

    void edit(Page *p, std::optional<Row> original = std::nullopt)
    {
        EditorDialog dialog(this);
        const QString title = original ? "Карточка сертификата" : "Новый сертификат";
        dialog.setWindowTitle(title);
        auto *grid = new QGridLayout(&dialog);
        grid->setContentsMargins(23, 23, 23, 23);
        grid->setHorizontalSpacing(14);
        grid->setVerticalSpacing(14);
        grid->setSizeConstraint(QLayout::SetFixedSize);
        grid->addWidget(label(title, false, 22), 0, 0, 1, 2);
        QVector<QLineEdit *> entries;
        for (int i = SerialNumber; i < Status; ++i) {
            grid->addWidget(label(Fields[i] + (isDateField(i) ? " (ГГГГ-ММ-ДД)" : "")), i + 1, 0);
            auto *field = new QLineEdit(original ? original->fields[i] : QString{});
            field->setFixedWidth(353);
            grid->addWidget(field, i + 1, 1);
            entries.append(field);
        }
        auto *revoked = new QCheckBox("Сертификат отозван");
        revoked->setChecked(original && original->fields[Status] == Statuses[2]);
        grid->addWidget(revoked, 7, 1);
        auto *actions = new QHBoxLayout;
        auto *saveButton = button("Сохранить", true);
        auto *cancel = button("Отмена");
        bool deleted = false;
        const auto submit = [this, p, &dialog](const auto &operation) {
            try {
                operation();
                dialog.accept();
            } catch (const std::exception &error) {
                message(&dialog, QMessageBox::Critical, dialog.windowTitle(), friendly(error));
                if (const auto *db = dynamic_cast<const DatabaseError *>(&error); db && db->state == "40001")
                    reload(p);
            }
        };
        if (original) {
            auto *remove = button("Удалить запись");
            actions->addWidget(remove);
            connect(remove, &QPushButton::clicked, &dialog, [&] {
                if (QMessageBox::question(&dialog, "Удаление записи",
                        "Удалить сертификат " + original->fields[SerialNumber] + "? Это действие нельзя отменить.",
                        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                    return;
                submit([&] {
                    registry_.remove(*original);
                    deleted = true;
                });
            });
        }
        actions->addStretch();
        actions->addWidget(cancel);
        actions->addWidget(saveButton);
        grid->setRowMinimumHeight(8, 2);
        grid->addLayout(actions, 9, 0, 1, 2);
        const auto save = [&] {
            QStringList fields;
            for (const auto *entry : entries)
                fields << entry->text();
            submit([&] {
                if (original)
                    registry_.update(std::move(fields), revoked->isChecked(), *original);
                else
                    registry_.add(std::move(fields), revoked->isChecked());
            });
        };
        connect(saveButton, &QPushButton::clicked, &dialog, save);
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        for (auto *field : entries)
            connect(field, &QLineEdit::returnPressed, &dialog, save);
        entries.first()->setFocus();
        if (dialog.exec() == QDialog::Accepted) {
            reload(p);
            notice_->setText(deleted ? "Сертификат удалён" : original ? "Изменения сохранены" : "Сертификат добавлен");
        }
    }

    void showSummary(Page *p)
    {
        auto owner = p->owner->text().trimmed();
        if (owner.isEmpty()) {
            const int index = selected(p);
            if (index >= 0)
                owner = p->data.rows.at(index).fields[Owner];
        }
        const QString title = "Сводка владельца";
        if (owner.isEmpty()) {
            message(this, QMessageBox::Information, title, "Введите имя владельца или выберите его запись.");
            return;
        }
        try {
            const auto result = registry_.summary(owner);
            if (result.groups.isEmpty()) {
                message(this, QMessageBox::Information, title, "У этого владельца записей нет.");
                return;
            }
            qint64 total = 0;
            for (auto count : result.groups)
                total += count;
            QStringList lines{owner, "", QString("Всего сертификатов: %1").arg(total)};
            for (const auto &status : Statuses)
                lines << status + ": " + QString::number(result.groups.value(status));
            lines << QString("Истекают в ближайшие 30 дней: %1").arg(result.soon);
            if (result.closest.isValid())
                lines << QString("Ближайшее окончание: %1 (%2 дн.)")
                    .arg(result.closest.toString("dd.MM.yyyy")).arg(QDate::currentDate().daysTo(result.closest));
            message(this, QMessageBox::Information, title, lines.join('\n'));
        } catch (const std::exception &error) {
            message(this, QMessageBox::Critical, title, friendly(error));
        }
    }

    void importFile(Page *p)
    {
        const auto file = QFileDialog::getOpenFileName(this, "Выбрать файл реестра", {},
                                                       "Реестр сертификатов (*.dat);;Все файлы (*)");
        if (file.isEmpty())
            return;
        try {
            const int count = registry_.importLegacy(file);
            resetPage(p);
            notice_->setText(QString("Импортировано записей: %1").arg(count));
        } catch (const std::exception &error) {
            message(this, QMessageBox::Critical, "Импорт прерван", friendly(error));
        }
    }

    void exportFile(Page *p, bool csv)
    {
        const QString extension = csv ? "csv" : "json";
        auto file = QFileDialog::getSaveFileName(this, "Сохранить отчёт",
            "отчёт-" + QDate::currentDate().toString(Qt::ISODate) + '.' + extension,
            csv ? "CSV (*.csv)" : "JSON (*.json)");
        if (file.isEmpty())
            return;
        if (QFileInfo(file).suffix().isEmpty())
            file += '.' + extension;
        try {
            notice_->setText(QString("Отчёт сохранён. Записей: %1").arg(registry_.exportReport(p->filters, file, csv)));
        } catch (const std::exception &error) {
            message(this, QMessageBox::Critical, "Экспорт прерван", friendly(error));
        }
    }

    Registry &registry_;
    QVBoxLayout *layout_{};
    QWidget *screen_{};
    QFrame *loginBox_{};
    QLabel *notice_{};
    QElapsedTimer lastError_;
};
}

int main(int argc, char **argv)
{
    umask(0077);
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setFont(QFont("DejaVu Sans", 10));
    app.setStyleSheet(Style);
    QCommandLineParser parser;
    parser.setApplicationDescription(Title);
    parser.addHelpOption();
    parser.addOption({"socket", "Каталог локального сокета PostgreSQL", "path"});
    parser.addOption({"port", "Номер порта локального сокета", "port", "5432"});
    parser.process(app);
    try {
        bool ok = false;
        const int port = parser.value("port").toInt(&ok);
        if (!ok)
            throw std::runtime_error("Укажите допустимый номер порта.");
        const QDir application(QCoreApplication::applicationDirPath());
        QFile installedPath(application.filePath("cluster-path"));
        const bool installed = installedPath.exists();
        if (installed && !installedPath.open(QIODevice::ReadOnly))
            throw std::runtime_error("Не удалось прочитать путь к локальному реестру.");
        auto home = qEnvironmentVariable("CERTCONTROL_PG_HOME");
        if (home.isEmpty())
            home = installed ? QString::fromUtf8(installedPath.readAll()).trimmed() : application.filePath("database");
        const auto queries = application.filePath(installed ? "sql/queries.sql" : "src/sql/queries.sql");
        Registry registry(home, parser.value("socket"), port, queries);
        Window window(registry);
        window.show();
        return app.exec();
    } catch (const std::exception &error) {
        message(nullptr, QMessageBox::Critical, Title, friendly(error));
        return 1;
    }
}
