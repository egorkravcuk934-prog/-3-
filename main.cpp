// Исследование точности простого фильтра подозрительных сообщений.
//
// Программа генерирует условные сообщения двух типов (обычные и мошеннические)
// с двумя признаками: «требование срочного действия» и «внешняя ссылка».
// Сравниваются три правила обнаружения при трёх долях мошеннических сообщений.
// Для каждого из 9 сочетаний генерируется 100 000 сообщений.
//
// Результаты: таблица в консоли, файл results.csv и два графика в формате SVG
// (misses.svg — пропуски, false_alarms.svg — ложные тревоги).
// После расчёта доступна ручная проверка правил для введённых признаков.
//
// Порядок в файле: типы и константы -> прототипы функций -> main() -> реализации.
//
// Сборка:  g++ -std=c++17 -O2 -o course-work main.cpp

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifdef _MSC_VER
// Visual Studio: хранить русские строки в UTF-8 (как и вывод в консоль),
// иначе вместо букв печатаются знаки вопроса.
#pragma execution_character_set("utf-8")
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // иначе windows.h в Visual Studio ломает std::max
#endif
#include <windows.h>
#endif

// ===========================================================================
// Типы данных и константы
// ===========================================================================

// Признаки сообщения — единственное, что «видит» фильтр.
struct Features {
    bool urgent;  // требование срочного действия
    bool link;    // внешняя ссылка
};

// Сообщение целиком: признаки + истинный тип.
// Поле isFraud используется только для проверки решения после его принятия.
struct Message {
    Features features;
    bool isFraud;
};

// Правило обнаружения: по признакам возвращает true, если нужна тревога.
using Rule = bool (*)(const Features&);

struct RuleInfo {
    const char* name;  // название правила
    Rule fn;           // функция правила
};

// Итоги одного эксперимента (одно правило, одна доля мошенничества).
struct Result {
    double fraudShare = 0;
    int ruleIndex = 0;
    long total = 0;
    long fraud = 0;        // всего мошеннических
    long normal = 0;       // всего обычных
    long detected = 0;     // мошенническое и помечено (обнаружено)
    long missed = 0;       // мошенническое и не помечено (пропуск)
    long falseAlarm = 0;   // обычное, но помечено (ложная тревога)
    long correctPass = 0;  // обычное и не помечено (верный пропуск)
};

// Теоретические вероятности для сравнения с моделированием.
struct Theory {
    double tpr;       // P(тревога | мошенническое)
    double fpr;       // P(тревога | обычное)
    double accuracy;  // ожидаемая доля верных решений
};

// Вероятности признаков для каждого типа сообщений (по условию задачи).
const double P_URGENT_NORMAL = 0.20;
const double P_LINK_NORMAL   = 0.30;
const double P_URGENT_FRAUD  = 0.70;
const double P_LINK_FRAUD    = 0.80;

const int MESSAGES_PER_RUN = 100000;
const std::uint32_t SEED   = 20261127;  // фиксированное зерно — воспроизводимость

const std::array<double, 3> FRAUD_SHARES = {0.10, 0.30, 0.50};

const int RULE_COUNT = 3;  // число правил обнаружения

// ===========================================================================
// Прототипы функций
// ===========================================================================

// Генерация сообщений
bool chance(std::mt19937& rng, double p);
Message generateMessage(std::mt19937& rng, double fraudShare);

// Правила обнаружения (получают только признаки, истинный тип им недоступен)
bool ruleBoth(const Features& f);  // тревога, если есть оба признака
bool ruleAny(const Features& f);   // тревога, если есть хотя бы один признак
bool ruleLink(const Features& f);  // тревога, если есть внешняя ссылка

// Эксперимент и его оценка
std::array<Result, RULE_COUNT> runExperiment(double fraudShare, std::uint32_t seed);
double accuracy(const Result& r);
double missRate(const Result& r);
double falseAlarmRate(const Result& r);
Theory theory(double fraudShare, int ruleIndex);
int bestRule(const std::vector<Result>& results, int shareIndex);

// Проверка правил
bool verifyRules();
double fraudProbability(const Features& f, double fraudShare);
void manualCheck();

// Вывод результатов
std::string pct(double x, int digits = 1);
int utf8Length(const std::string& s);
std::string padRight(const std::string& s, int width);
std::string padLeft(const std::string& s, int width);
void printTable(const std::vector<Result>& results);
bool writeCsv(const std::vector<Result>& results, const std::string& path);
bool writeBarChart(const std::vector<Result>& results, const std::string& path,
                   const std::string& title, const std::string& yLabel,
                   long Result::*field);

// Таблица правил (использует прототипы выше).
const std::array<RuleInfo, RULE_COUNT> RULES = {{
    {"Оба признака (И)",      ruleBoth},
    {"Хотя бы один (ИЛИ)",    ruleAny},
    {"Только внешняя ссылка", ruleLink},
}};

// ===========================================================================
// Главная функция
// ===========================================================================

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    // 1. Проверка правил на всех четырёх сочетаниях признаков.
    if (!verifyRules()) return 1;

    // 2. Моделирование: 3 доли мошенничества x 3 правила.
    // Для каждой доли набор из 100 000 сообщений генерируется один раз,
    // и к каждому сообщению сразу применяются все три правила.
    std::vector<Result> results;
    for (int s = 0; s < (int)FRAUD_SHARES.size(); ++s) {
        const std::array<Result, RULE_COUNT> r = runExperiment(FRAUD_SHARES[s], SEED + (std::uint32_t)s);
        results.insert(results.end(), r.begin(), r.end());
    }

    // 3. Вывод таблицы и лучшего правила для каждой доли.
    printTable(results);
    std::cout << "Лучшее правило по доле верных решений:\n";
    for (int s = 0; s < (int)FRAUD_SHARES.size(); ++s) {
        const int best = bestRule(results, s);
        std::cout << "  доля " << pct(FRAUD_SHARES[s], 0) << ": " << RULES[best].name << " ("
                  << pct(accuracy(results[s * RULE_COUNT + best]), 2) << ")\n";
    }

    // 4. Сохранение таблицы и графиков в файлы (каждая функция сообщает,
    // если файл не удалось открыть или записать).
    const bool csvOk = writeCsv(results, "results.csv");
    const bool missOk = writeBarChart(results, "misses.svg", "Пропущенные мошеннические сообщения",
                                      "Количество пропусков", &Result::missed);
    const bool alarmOk = writeBarChart(results, "false_alarms.svg", "Ошибочно помеченные обычные сообщения",
                                       "Количество ложных тревог", &Result::falseAlarm);
    if (csvOk && missOk && alarmOk)
        std::cout << "\nФайлы сохранены: results.csv, misses.svg, false_alarms.svg\n";
    else
        std::cout << "\nНе все файлы удалось сохранить (см. сообщения об ошибках выше).\n";

    // 5. Ручная проверка правил.
    manualCheck();
    return 0;
}

// ===========================================================================
// Реализации функций
// ===========================================================================

// ----- Генерация сообщений -------------------------------------------------

// Возвращает true с вероятностью p.
bool chance(std::mt19937& rng, double p) {
    std::uniform_real_distribution<double> uni(0.0, 1.0);
    return uni(rng) < p;
}

// Создаёт одно сообщение: сначала тип, затем независимо два признака.
Message generateMessage(std::mt19937& rng, double fraudShare) {
    Message m;
    m.isFraud = chance(rng, fraudShare);
    if (m.isFraud) {
        m.features.urgent = chance(rng, P_URGENT_FRAUD);
        m.features.link   = chance(rng, P_LINK_FRAUD);
    } else {
        m.features.urgent = chance(rng, P_URGENT_NORMAL);
        m.features.link   = chance(rng, P_LINK_NORMAL);
    }
    return m;
}

// ----- Правила обнаружения -------------------------------------------------

bool ruleBoth(const Features& f) { return f.urgent && f.link; }
bool ruleAny(const Features& f)  { return f.urgent || f.link; }
bool ruleLink(const Features& f) { return f.link; }

// ----- Эксперимент и его оценка --------------------------------------------

// Генерирует MESSAGES_PER_RUN сообщений один раз и применяет к каждому
// сообщению все правила. Возвращает итоги для каждого правила.
std::array<Result, RULE_COUNT> runExperiment(double fraudShare, std::uint32_t seed) {
    std::mt19937 rng(seed);
    std::array<Result, RULE_COUNT> res;
    for (int k = 0; k < RULE_COUNT; ++k) {
        res[k].fraudShare = fraudShare;
        res[k].ruleIndex = k;
    }

    for (int i = 0; i < MESSAGES_PER_RUN; ++i) {
        const Message m = generateMessage(rng, fraudShare);
        for (int k = 0; k < RULE_COUNT; ++k) {
            const bool alarm = RULES[k].fn(m.features);  // решение — только по признакам

            // Проверка правильности решения по истинному типу.
            Result& r = res[k];
            ++r.total;
            if (m.isFraud) {
                ++r.fraud;
                if (alarm) ++r.detected; else ++r.missed;
            } else {
                ++r.normal;
                if (alarm) ++r.falseAlarm; else ++r.correctPass;
            }
        }
    }
    return res;
}

double accuracy(const Result& r) {
    return double(r.detected + r.correctPass) / r.total;
}

double missRate(const Result& r) {
    return r.fraud ? double(r.missed) / r.fraud : 0;
}

double falseAlarmRate(const Result& r) {
    return r.normal ? double(r.falseAlarm) / r.normal : 0;
}

// Теоретические вероятности тревоги и доля верных решений для правила.
Theory theory(double fraudShare, int ruleIndex) {
    auto alarmProb = [ruleIndex](double pu, double pl) {
        switch (ruleIndex) {
            case 0:  return pu * pl;                  // И
            case 1:  return 1 - (1 - pu) * (1 - pl);  // ИЛИ
            default: return pl;                       // ссылка
        }
    };
    Theory t;
    t.tpr = alarmProb(P_URGENT_FRAUD, P_LINK_FRAUD);
    t.fpr = alarmProb(P_URGENT_NORMAL, P_LINK_NORMAL);
    t.accuracy = fraudShare * t.tpr + (1 - fraudShare) * (1 - t.fpr);
    return t;
}

// Номер правила с наибольшей долей верных решений для доли shareIndex.
int bestRule(const std::vector<Result>& results, int shareIndex) {
    int best = 0;
    for (int k = 1; k < RULE_COUNT; ++k)
        if (accuracy(results[shareIndex * RULE_COUNT + k]) > accuracy(results[shareIndex * RULE_COUNT + best]))
            best = k;
    return best;
}

// ----- Проверка правил -----------------------------------------------------

// Проверяет решения всех правил на четырёх сочетаниях двух признаков.
bool verifyRules() {
    // Ожидаемые решения: {И, ИЛИ, Ссылка}
    struct Case { Features f; std::array<bool, RULE_COUNT> expected; };
    const Case cases[] = {
        {{false, false}, {false, false, false}},
        {{false, true }, {false, true,  true }},
        {{true,  false}, {false, true,  false}},
        {{true,  true }, {true,  true,  true }},
    };

    // Для каждого правила выводятся ожидаемое и фактически полученное решение.
    auto yn = [](bool b) { return padRight(b ? "тревога" : "—", 8); };
    std::cout << "Проверка правил на всех сочетаниях признаков (ожидаемое / фактическое)\n";
    std::cout << "  С | Л | " << padRight("Оба (И)", 17) << "| " << padRight("Хотя бы один", 17)
              << "| " << padRight("Только ссылка", 17) << "| Итог\n";
    std::cout << "    |   | ";
    for (int k = 0; k < RULE_COUNT; ++k) std::cout << padRight("ожид.", 8) << padRight("факт.", 9) << "| ";
    std::cout << "\n  " << std::string(72, '-') << "\n";
    bool allOk = true;
    for (const Case& c : cases) {
        bool ok = true;
        std::array<bool, RULE_COUNT> got{};
        for (int k = 0; k < RULE_COUNT; ++k) {
            got[k] = RULES[k].fn(c.f);
            ok = ok && (got[k] == c.expected[k]);
        }
        allOk = allOk && ok;
        std::cout << "  " << c.f.urgent << " | " << c.f.link << " | ";
        for (int k = 0; k < RULE_COUNT; ++k)
            std::cout << yn(c.expected[k]) << yn(got[k]) << " | ";
        std::cout << (ok ? "OK" : "ОШИБКА") << "\n";
    }
    std::cout << (allOk ? "Все 4 сочетания обработаны верно.\n\n"
                        : "ОБНАРУЖЕНА ОШИБКА В ПРАВИЛАХ!\n\n");
    return allOk;
}

// Вероятность того, что письмо с такими признаками мошенническое (формула Байеса).
double fraudProbability(const Features& f, double fraudShare) {
    auto likelihood = [&f](double pu, double pl) {
        return (f.urgent ? pu : 1 - pu) * (f.link ? pl : 1 - pl);
    };
    const double lf = fraudShare * likelihood(P_URGENT_FRAUD, P_LINK_FRAUD);
    const double ln = (1 - fraudShare) * likelihood(P_URGENT_NORMAL, P_LINK_NORMAL);
    return lf / (lf + ln);
}

// Ручная проверка: пользователь вводит признаки и видит решения правил.
void manualCheck() {
    std::cout << "\n=== Ручная проверка правил ===\n"
              << "Введите два признака письма через пробел (0 — нет, 1 — есть):\n"
              << "  первый — требование срочного действия, второй — внешняя ссылка.\n"
              << "Например: 1 0.  Для выхода введите q.\n";
    std::string line;
    while (true) {
        std::cout << "\nПризнаки (срочность ссылка): ";
        if (!std::getline(std::cin, line) || line == "q" || line == "Q") break;

        std::istringstream in(line);
        int u = -1, l = -1;
        if (!(in >> u >> l) || (u != 0 && u != 1) || (l != 0 && l != 1)) {
            std::cout << "Нужно ввести два числа, каждое 0 или 1. Например: 1 1\n";
            continue;
        }
        const Features f{u == 1, l == 1};

        std::cout << "  Срочность: " << (f.urgent ? "есть" : "нет")
                  << ", ссылка: " << (f.link ? "есть" : "нет") << "\n";
        for (const RuleInfo& rule : RULES)
            std::cout << "  " << padRight(rule.name, 24) << "-> "
                      << (rule.fn(f) ? "ТРЕВОГА" : "пропустить") << "\n";

        std::cout << "  Вероятность, что такое письмо мошенническое:";
        for (double p : FRAUD_SHARES)
            std::cout << "  при доле " << pct(p, 0) << " — " << pct(fraudProbability(f, p), 1) << ";";
        std::cout << "\n";
    }
}

// ----- Вывод результатов ---------------------------------------------------

// Число в процентах: 0.1234 -> "12.3%".
std::string pct(double x, int digits) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(digits) << x * 100 << "%";
    return s.str();
}

// std::setw считает байты, а русская буква в UTF-8 занимает 2 байта,
// поэтому текст выравнивается вручную по числу символов.
int utf8Length(const std::string& s) {
    int chars = 0;
    for (unsigned char ch : s)
        if ((ch & 0xC0) != 0x80) ++chars;
    return chars;
}

std::string padRight(const std::string& s, int width) {
    return s + std::string(std::max(0, width - utf8Length(s)), ' ');
}

std::string padLeft(const std::string& s, int width) {
    return std::string(std::max(0, width - utf8Length(s)), ' ') + s;
}

// Печатает таблицу девяти результатов.
void printTable(const std::vector<Result>& results) {
    std::cout << "Результаты моделирования (по " << MESSAGES_PER_RUN
              << " сообщений в каждом сочетании)\n"
              << "Точн.факт — доля верных решений по моделированию, "
              << "Точн.ожид — ожидаемая по теоретическому расчёту\n";
    std::cout << padRight("Доля", 7) << padRight("Правило", 24)
              << padLeft("Мошенн.", 10) << padLeft("Обнаруж.", 11)
              << padLeft("Пропущ.", 11) << padLeft("Ложные", 10)
              << padLeft("Точн.факт", 10) << padLeft("Точн.ожид", 10) << "\n";
    std::cout << std::string(93, '-') << "\n";

    for (const Result& r : results) {
        const Theory t = theory(r.fraudShare, r.ruleIndex);
        std::cout << padRight(pct(r.fraudShare, 0), 7)
                  << padRight(RULES[r.ruleIndex].name, 24)
                  << std::right
                  << std::setw(10) << r.fraud
                  << std::setw(11) << r.detected
                  << std::setw(11) << r.missed
                  << std::setw(10) << r.falseAlarm
                  << std::setw(10) << pct(accuracy(r), 2)
                  << std::setw(10) << pct(t.accuracy, 2) << "\n";
    }
    std::cout << "\n";
}

// Сохраняет все результаты в CSV (открывается в Excel).
// Возвращает false, если файл не удалось открыть или записать.
bool writeCsv(const std::vector<Result>& results, const std::string& path) {
    std::ofstream out(path, std::ios::binary);
    if (!out.is_open()) {
        std::cerr << "Ошибка: не удалось открыть файл " << path << " для записи\n";
        return false;
    }
    out << "\xEF\xBB\xBF";  // BOM, чтобы Excel правильно открыл кириллицу
    out << "Доля мошеннических;Правило;Всего;Мошеннических;Обычных;"
           "Обнаружено;Пропущено;Ложные тревоги;Верно пропущено;"
           "Доля верных решений;Доля пропусков;Доля ложных тревог;Теоретическая точность\n";
    out << std::fixed << std::setprecision(4);
    for (const Result& r : results) {
        out << r.fraudShare << ";" << RULES[r.ruleIndex].name << ";" << r.total << ";"
            << r.fraud << ";" << r.normal << ";" << r.detected << ";" << r.missed << ";"
            << r.falseAlarm << ";" << r.correctPass << ";" << accuracy(r) << ";"
            << missRate(r) << ";" << falseAlarmRate(r) << ";"
            << theory(r.fraudShare, r.ruleIndex).accuracy << "\n";
    }
    out.close();
    if (out.fail()) {
        std::cerr << "Ошибка: не удалось записать файл " << path << "\n";
        return false;
    }
    return true;
}

// Сгруппированная столбчатая диаграмма в SVG: группы — доли мошенничества,
// столбцы внутри группы — правила; field — какой счётчик рисовать.
// Возвращает false, если файл не удалось открыть или записать.
bool writeBarChart(const std::vector<Result>& results, const std::string& path,
                   const std::string& title, const std::string& yLabel,
                   long Result::*field) {
    const int W = 760, H = 460;
    const int left = 80, right = 30, top = 60, bottom = 90;
    const int plotW = W - left - right, plotH = H - top - bottom;
    const char* colors[3] = {"#2a6fdb", "#e0663a", "#2f9e6b"};

    long maxVal = 1;
    for (const Result& r : results) maxVal = std::max(maxVal, r.*field);
    // Округляем верх шкалы до «красивого» числа.
    long step = 5000;
    while (maxVal / step > 8) step *= 2;
    const long yMax = ((maxVal + step - 1) / step) * step;

    std::ofstream s(path, std::ios::binary);
    if (!s.is_open()) {
        std::cerr << "Ошибка: не удалось открыть файл " << path << " для записи\n";
        return false;
    }
    s << "<svg xmlns='http://www.w3.org/2000/svg' width='" << W << "' height='" << H
      << "' viewBox='0 0 " << W << " " << H << "' font-family='Segoe UI, Arial, sans-serif'>\n";
    s << "<rect width='100%' height='100%' fill='white'/>\n";
    s << "<text x='" << W / 2 << "' y='32' text-anchor='middle' font-size='18' font-weight='600'>"
      << title << "</text>\n";

    // Сетка и подписи оси Y
    for (long v = 0; v <= yMax; v += step) {
        const double y = top + plotH - double(v) / yMax * plotH;
        s << "<line x1='" << left << "' x2='" << left + plotW << "' y1='" << y << "' y2='" << y
          << "' stroke='#e3e3e3'/>\n";
        s << "<text x='" << left - 8 << "' y='" << y + 4
          << "' text-anchor='end' font-size='12' fill='#555'>" << v << "</text>\n";
    }
    s << "<text transform='translate(22," << top + plotH / 2
      << ") rotate(-90)' text-anchor='middle' font-size='13' fill='#333'>" << yLabel << "</text>\n";

    // Столбцы
    const int groups = 3, bars = 3;
    const double groupW = double(plotW) / groups;
    const double barW = groupW * 0.22;
    for (int g = 0; g < groups; ++g) {
        const double gx = left + g * groupW + (groupW - bars * barW) / 2;
        for (int b = 0; b < bars; ++b) {
            const long v = results[g * bars + b].*field;
            const double h = double(v) / yMax * plotH;
            const double x = gx + b * barW;
            const double y = top + plotH - h;
            s << "<rect x='" << x + 2 << "' y='" << y << "' width='" << barW - 4 << "' height='" << h
              << "' fill='" << colors[b] << "'/>\n";
            s << "<text x='" << x + barW / 2 << "' y='" << y - 5
              << "' text-anchor='middle' font-size='11' fill='#333'>" << v << "</text>\n";
        }
        s << "<text x='" << left + g * groupW + groupW / 2 << "' y='" << top + plotH + 22
          << "' text-anchor='middle' font-size='13'>Доля мошеннических "
          << int(std::lround(FRAUD_SHARES[g] * 100)) << "%</text>\n";
    }
    s << "<line x1='" << left << "' x2='" << left + plotW << "' y1='" << top + plotH << "' y2='"
      << top + plotH << "' stroke='#333'/>\n";

    // Легенда
    double lx = left + 40;
    for (int b = 0; b < bars; ++b) {
        s << "<rect x='" << lx << "' y='" << H - 38 << "' width='14' height='14' fill='"
          << colors[b] << "'/>\n";
        s << "<text x='" << lx + 20 << "' y='" << H - 26 << "' font-size='13'>"
          << RULES[b].name << "</text>\n";
        lx += 210;
    }
    s << "</svg>\n";
    s.close();
    if (s.fail()) {
        std::cerr << "Ошибка: не удалось записать файл " << path << "\n";
        return false;
    }
    return true;
}
