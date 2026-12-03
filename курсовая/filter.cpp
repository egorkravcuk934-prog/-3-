// Исследование точности простого фильтра подозрительных сообщений.
//
// Программа генерирует условные сообщения двух типов (обычные и мошеннические)
// с двумя признаками: «требование срочного действия» и «внешняя ссылка».
// Сравниваются три правила обнаружения при трёх долях мошеннических сообщений.
// Для каждого из 9 сочетаний генерируется 100 000 сообщений.
//
// Результаты: таблица в консоли, файл results.csv и два графика в формате SVG
// (misses.svg — пропуски, false_alarms.svg — ложные тревоги).
//
// Сборка:  g++ -std=c++17 -O2 -o filter filter.cpp

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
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

// ---------------------------------------------------------------------------
// Модель сообщения
// ---------------------------------------------------------------------------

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

// Вероятности признаков для каждого типа сообщений (по условию задачи).
constexpr double P_URGENT_NORMAL = 0.20;
constexpr double P_LINK_NORMAL   = 0.30;
constexpr double P_URGENT_FRAUD  = 0.70;
constexpr double P_LINK_FRAUD    = 0.80;

constexpr int MESSAGES_PER_RUN = 100000;
constexpr std::uint32_t SEED   = 20261127;  // фиксированное зерно — воспроизводимость

class MessageGenerator {
public:
    explicit MessageGenerator(std::uint32_t seed) : rng_(seed), uni_(0.0, 1.0) {}

    Message next(double fraudShare) {
        Message m;
        m.isFraud = chance(fraudShare);
        // Признаки внутри каждого типа появляются независимо друг от друга.
        if (m.isFraud) {
            m.features.urgent = chance(P_URGENT_FRAUD);
            m.features.link   = chance(P_LINK_FRAUD);
        } else {
            m.features.urgent = chance(P_URGENT_NORMAL);
            m.features.link   = chance(P_LINK_NORMAL);
        }
        return m;
    }

private:
    bool chance(double p) { return uni_(rng_) < p; }

    std::mt19937 rng_;
    std::uniform_real_distribution<double> uni_;
};

// ---------------------------------------------------------------------------
// Правила обнаружения. Получают ТОЛЬКО признаки, истинный тип им недоступен.
// ---------------------------------------------------------------------------

using Rule = bool (*)(const Features&);

bool ruleBoth(const Features& f)   { return f.urgent && f.link; }  // оба признака
bool ruleAny(const Features& f)    { return f.urgent || f.link; }  // хотя бы один
bool ruleLink(const Features& f)   { return f.link; }              // есть ссылка

struct RuleInfo {
    const char* name;      // полное название
    const char* shortName; // короткое название для графиков
    Rule fn;
};

const std::array<RuleInfo, 3> RULES = {{
    {"Оба признака (И)",       "Оба (И)",       ruleBoth},
    {"Хотя бы один (ИЛИ)",     "Хотя бы один",  ruleAny},
    {"Только внешняя ссылка",  "Ссылка",        ruleLink},
}};

const std::array<double, 3> FRAUD_SHARES = {0.10, 0.30, 0.50};

// ---------------------------------------------------------------------------
// Подсчёт результатов
// ---------------------------------------------------------------------------

struct Result {
    double fraudShare = 0;
    int ruleIndex = 0;
    long total = 0;
    long fraud = 0;        // всего мошеннических
    long normal = 0;       // всего обычных
    long detected = 0;     // TP: мошенническое и помечено
    long missed = 0;       // FN: мошенническое и не помечено
    long falseAlarm = 0;   // FP: обычное, но помечено
    long correctPass = 0;  // TN: обычное и не помечено

    double accuracy() const { return double(detected + correctPass) / total; }
    double missRate() const { return fraud ? double(missed) / fraud : 0; }
    double falseAlarmRate() const { return normal ? double(falseAlarm) / normal : 0; }
};

Result runExperiment(double fraudShare, int ruleIndex, std::uint32_t seed) {
    MessageGenerator gen(seed);
    Result r;
    r.fraudShare = fraudShare;
    r.ruleIndex = ruleIndex;
    const Rule rule = RULES[ruleIndex].fn;

    for (int i = 0; i < MESSAGES_PER_RUN; ++i) {
        const Message m = gen.next(fraudShare);
        const bool alarm = rule(m.features);  // решение — только по признакам

        // Проверка правильности решения по истинному типу.
        ++r.total;
        if (m.isFraud) {
            ++r.fraud;
            alarm ? ++r.detected : ++r.missed;
        } else {
            ++r.normal;
            alarm ? ++r.falseAlarm : ++r.correctPass;
        }
    }
    return r;
}

// Теоретические значения для сравнения с моделированием.
struct Theory { double tpr, fpr, accuracy; };

Theory theory(double p, int ruleIndex) {
    auto prob = [&](double pu, double pl) {
        switch (ruleIndex) {
            case 0:  return pu * pl;                     // И
            case 1:  return 1 - (1 - pu) * (1 - pl);     // ИЛИ
            default: return pl;                          // ссылка
        }
    };
    Theory t;
    t.tpr = prob(P_URGENT_FRAUD, P_LINK_FRAUD);
    t.fpr = prob(P_URGENT_NORMAL, P_LINK_NORMAL);
    t.accuracy = p * t.tpr + (1 - p) * (1 - t.fpr);
    return t;
}

// ---------------------------------------------------------------------------
// Проверка правил на всех четырёх сочетаниях двух признаков
// ---------------------------------------------------------------------------

bool verifyRules() {
    // Ожидаемые решения: {И, ИЛИ, Ссылка}
    struct Case { Features f; std::array<bool, 3> expected; };
    const Case cases[] = {
        {{false, false}, {false, false, false}},
        {{false, true }, {false, true,  true }},
        {{true,  false}, {false, true,  false}},
        {{true,  true }, {true,  true,  true }},
    };

    std::cout << "Проверка правил на всех сочетаниях признаков\n";
    std::cout << "  Срочность | Ссылка | Оба (И) | Хотя бы один | Ссылка  | Итог\n";
    std::cout << "  ----------+--------+---------+--------------+---------+-----\n";
    bool allOk = true;
    for (const Case& c : cases) {
        bool ok = true;
        std::array<bool, 3> got{};
        for (int k = 0; k < 3; ++k) {
            got[k] = RULES[k].fn(c.f);
            ok = ok && (got[k] == c.expected[k]);
        }
        allOk = allOk && ok;
        auto yn = [](bool b) { return b ? "тревога" : "  —    "; };
        std::cout << "      " << c.f.urgent << "     |   " << c.f.link << "    | "
                  << yn(got[0]) << " |   " << yn(got[1]) << "    | " << yn(got[2])
                  << " | " << (ok ? "OK" : "ОШИБКА") << "\n";
    }
    std::cout << (allOk ? "Все 4 сочетания обработаны верно.\n\n"
                        : "ОБНАРУЖЕНА ОШИБКА В ПРАВИЛАХ!\n\n");
    return allOk;
}

// ---------------------------------------------------------------------------
// Ручная проверка: пользователь сам задаёт признаки письма
// ---------------------------------------------------------------------------

// Вспомогательные функции вывода (определены ниже).
std::string pct(double x, int digits);
std::string padRight(const std::string& s, int width);

// Вероятность того, что письмо с такими признаками мошенническое (формула Байеса).
double fraudProbability(const Features& f, double fraudShare) {
    auto likelihood = [&](double pu, double pl) {
        return (f.urgent ? pu : 1 - pu) * (f.link ? pl : 1 - pl);
    };
    const double lf = fraudShare * likelihood(P_URGENT_FRAUD, P_LINK_FRAUD);
    const double ln = (1 - fraudShare) * likelihood(P_URGENT_NORMAL, P_LINK_NORMAL);
    return lf / (lf + ln);
}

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

// ---------------------------------------------------------------------------
// Вывод: таблица, CSV, SVG-графики
// ---------------------------------------------------------------------------

std::string pct(double x, int digits = 1) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(digits) << x * 100 << "%";
    return s.str();
}

// std::setw считает байты, а русская буква в UTF-8 занимает 2 байта,
// поэтому для текста выравниваем вручную по числу символов.
int utf8Length(const std::string& s) {
    int chars = 0;
    for (unsigned char ch : s) if ((ch & 0xC0) != 0x80) ++chars;
    return chars;
}
std::string padRight(const std::string& s, int width) {
    return s + std::string(std::max(0, width - utf8Length(s)), ' ');
}
std::string padLeft(const std::string& s, int width) {
    return std::string(std::max(0, width - utf8Length(s)), ' ') + s;
}

void printTable(const std::vector<Result>& results) {
    std::cout << "Результаты моделирования (по " << MESSAGES_PER_RUN
              << " сообщений в каждом сочетании)\n";
    std::cout << padRight("Доля", 7) << padRight("Правило", 24)
              << padLeft("Мошенн.", 10) << padLeft("Обнаруж.", 11)
              << padLeft("Пропущ.", 11) << padLeft("Ложные", 10)
              << padLeft("Точность", 10) << padLeft("Теория", 10) << "\n";
    std::cout << std::string(93, '-') << "\n";

    for (const Result& r : results) {
        const Theory t = theory(r.fraudShare, r.ruleIndex);
        std::cout << padRight(pct(r.fraudShare, 0), 7)
                  << padRight(RULES[r.ruleIndex].name, 24);
        std::cout << std::right
                  << std::setw(10) << r.fraud
                  << std::setw(11) << r.detected
                  << std::setw(11) << r.missed
                  << std::setw(10) << r.falseAlarm
                  << std::setw(10) << pct(r.accuracy(), 2)
                  << std::setw(10) << pct(t.accuracy, 2) << "\n";
    }
    std::cout << "\n";
}

void writeCsv(const std::vector<Result>& results, const std::string& path) {
    std::ofstream out(path, std::ios::binary);
    out << "\xEF\xBB\xBF";  // BOM, чтобы Excel правильно открыл кириллицу
    out << "Доля мошеннических;Правило;Всего;Мошеннических;Обычных;"
           "Обнаружено;Пропущено;Ложные тревоги;Верно пропущено;"
           "Доля верных решений;Доля пропусков;Доля ложных тревог;Теоретическая точность\n";
    out << std::fixed << std::setprecision(4);
    for (const Result& r : results) {
        out << r.fraudShare << ";" << RULES[r.ruleIndex].name << ";" << r.total << ";"
            << r.fraud << ";" << r.normal << ";" << r.detected << ";" << r.missed << ";"
            << r.falseAlarm << ";" << r.correctPass << ";" << r.accuracy() << ";"
            << r.missRate() << ";" << r.falseAlarmRate() << ";"
            << theory(r.fraudShare, r.ruleIndex).accuracy << "\n";
    }
}

// Сгруппированная столбчатая диаграмма: группы — доли мошенничества,
// столбцы внутри группы — правила.
void writeBarChart(const std::vector<Result>& results, const std::string& path,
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
    long yMax = ((maxVal + step - 1) / step) * step;

    std::ofstream s(path, std::ios::binary);
    s << "<svg xmlns='http://www.w3.org/2000/svg' width='" << W << "' height='" << H
      << "' viewBox='0 0 " << W << " " << H << "' font-family='Segoe UI, Arial, sans-serif'>\n";
    s << "<rect width='100%' height='100%' fill='white'/>\n";
    s << "<text x='" << W / 2 << "' y='32' text-anchor='middle' font-size='18' font-weight='600'>"
      << title << "</text>\n";

    // Сетка и подписи оси Y
    for (long v = 0; v <= yMax; v += step) {
        double y = top + plotH - double(v) / yMax * plotH;
        s << "<line x1='" << left << "' x2='" << left + plotW << "' y1='" << y << "' y2='" << y
          << "' stroke='#e3e3e3'/>\n";
        s << "<text x='" << left - 8 << "' y='" << y + 4
          << "' text-anchor='end' font-size='12' fill='#555'>" << v << "</text>\n";
    }
    s << "<text transform='translate(22," << top + plotH / 2
      << ") rotate(-90)' text-anchor='middle' font-size='13' fill='#333'>" << yLabel << "</text>\n";

    const int groups = 3, bars = 3;
    const double groupW = double(plotW) / groups;
    const double barW = groupW * 0.22;
    for (int g = 0; g < groups; ++g) {
        double gx = left + g * groupW + (groupW - bars * barW) / 2;
        for (int b = 0; b < bars; ++b) {
            const Result& r = results[g * bars + b];
            long v = r.*field;
            double h = double(v) / yMax * plotH;
            double x = gx + b * barW;
            double y = top + plotH - h;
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
}

// ---------------------------------------------------------------------------

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    if (!verifyRules()) return 1;

    std::vector<Result> results;
    for (std::size_t s = 0; s < FRAUD_SHARES.size(); ++s)
        for (int k = 0; k < (int)RULES.size(); ++k)
            // Одно и то же зерно для всех правил при данной доле: правила
            // сравниваются на одном и том же наборе сообщений.
            results.push_back(runExperiment(FRAUD_SHARES[s], k, SEED + (std::uint32_t)s));

    printTable(results);

    // Лучшее правило по доле верных решений для каждой доли мошенничества.
    std::cout << "Лучшее правило по доле верных решений:\n";
    for (std::size_t s = 0; s < FRAUD_SHARES.size(); ++s) {
        int best = 0;
        for (int k = 1; k < 3; ++k)
            if (results[s * 3 + k].accuracy() > results[s * 3 + best].accuracy()) best = k;
        std::cout << "  доля " << pct(FRAUD_SHARES[s], 0) << ": " << RULES[best].name << " ("
                  << pct(results[s * 3 + best].accuracy(), 2) << ")\n";
    }

    writeCsv(results, "results.csv");
    writeBarChart(results, "misses.svg", "Пропущенные мошеннические сообщения",
                  "Количество пропусков", &Result::missed);
    writeBarChart(results, "false_alarms.svg", "Ошибочно помеченные обычные сообщения",
                  "Количество ложных тревог", &Result::falseAlarm);
    std::cout << "\nФайлы: results.csv, misses.svg, false_alarms.svg\n";

    manualCheck();
    return 0;
}
