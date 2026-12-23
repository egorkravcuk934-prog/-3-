// Контрольный пример и проверка отдельных функций main.cpp для отчётов.
// Вызывает функции программы и печатает фактические значения (ключ=значение).
//
// Сборка из корня проекта:
//   g++ -std=c++17 -O2 -o check-functions tests/check_functions.cpp

#define main course_main  // main() программы не должна мешать main() проверки
#include "../main.cpp"
#undef main

#include <cstdio>

// Прототипы
void checkControlExample();
void checkRules();
void checkGeneration();
void checkAccuracy();
void checkTheory();
void checkOutput();
template <class T> void show(const std::string& key, const T& value);
Result makeResult(long fraud, long normal, long missed, long falseAlarm);
int countInFile(const std::string& path, const std::string& what);

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::cout << std::boolalpha << std::fixed << std::setprecision(4);
    checkControlExample();
    checkRules();
    checkGeneration();
    checkAccuracy();
    checkTheory();
    checkOutput();
    return 0;
}

// Реализации

template <class T> void show(const std::string& key, const T& value) {
    std::cout << key << "=" << value << "\n";
}

Result makeResult(long fraud, long normal, long missed, long falseAlarm) {
    Result r;
    r.fraud = fraud;
    r.normal = normal;
    r.missed = missed;
    r.falseAlarm = falseAlarm;
    return r;
}

int countInFile(const std::string& path, const std::string& what) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream buf;
    buf << in.rdbuf();
    const std::string s = buf.str();
    int n = 0;
    for (std::size_t pos = s.find(what); pos != std::string::npos; pos = s.find(what, pos + what.size())) ++n;
    return n;
}

// Контрольный пример: 10 заданных сообщений, те же, что в ручном расчёте отчёта.
void checkControlExample() {
    const std::vector<Message> messages = {
        {{true, true}, true},    {{true, true}, true},    {{true, true}, true},   {{true, false}, true},
        {{false, false}, false}, {{false, false}, false}, {{false, false}, false},
        {{false, true}, false},  {{true, false}, false},  {{true, false}, false},
    };
    std::vector<Result> results(RULE_COUNT);
    for (std::size_t i = 0; i < messages.size(); ++i) {
        const Message& m = messages[i];
        std::string decisions;
        for (int k = 0; k < RULE_COUNT; ++k) {
            const bool alarm = RULES[k].fn(m.features);
            decisions += alarm ? '1' : '0';
            Result& r = results[k];
            ++(m.isFraud ? r.fraud : r.normal);
            if (m.isFraud && !alarm) ++r.missed;
            if (!m.isFraud && alarm) ++r.falseAlarm;
        }
        show("control.msg" + std::to_string(i + 1),
             std::string(m.isFraud ? "М" : "О") + (m.features.urgent ? "1" : "0") + (m.features.link ? "1" : "0") + decisions);
    }
    for (int k = 0; k < RULE_COUNT; ++k) {
        const std::string key = "control." + std::to_string(k);
        show(key + ".detected", results[k].fraud - results[k].missed);
        show(key + ".missed", results[k].missed);
        show(key + ".falseAlarm", results[k].falseAlarm);
        show(key + ".accuracy", accuracy(results[k]));
    }
    show("control.best", bestRule(results, 0));
}

// ruleBoth, ruleAny, ruleLink: все сочетания и доли тревог на модельных данных.
void checkRules() {
    for (int u = 0; u <= 1; ++u)
        for (int l = 0; l <= 1; ++l) {
            const Features f{u == 1, l == 1};
            const std::string key = "rules." + std::to_string(u) + std::to_string(l);
            show(key + ".both", ruleBoth(f));
            show(key + ".any", ruleAny(f));
            show(key + ".link", ruleLink(f));
        }
    const auto r = runExperiment(0.50, SEED + 2);
    for (int k = 0; k < RULE_COUNT; ++k) {
        show("rates." + std::to_string(k) + ".tpr", double(r[k].fraud - r[k].missed) / r[k].fraud);
        show("rates." + std::to_string(k) + ".fpr", double(r[k].falseAlarm) / r[k].normal);
    }
}

// chance, generateMessage, runExperiment: частоты и воспроизводимость.
void checkGeneration() {
    const int n = 1000000;
    std::mt19937 rng(SEED);
    for (double p : {0.0, 0.2, 0.7, 1.0}) {
        int hits = 0;
        for (int i = 0; i < n; ++i) hits += chance(rng, p);
        show("chance." + pct(p, 0), double(hits) / n);
    }

    long cnt[2] = {0, 0}, urgent[2] = {0, 0}, link[2] = {0, 0}, both[2] = {0, 0};
    for (int i = 0; i < n; ++i) {
        const Message m = generateMessage(rng, 0.30);
        const int c = m.isFraud;
        ++cnt[c];
        urgent[c] += m.features.urgent;
        link[c] += m.features.link;
        both[c] += m.features.urgent && m.features.link;
    }
    show("gen.fraudShare", double(cnt[1]) / n);
    for (int c = 0; c <= 1; ++c) {
        const std::string key = c ? "gen.fraud" : "gen.normal";
        show(key + ".urgent", double(urgent[c]) / cnt[c]);
        show(key + ".link", double(link[c]) / cnt[c]);
        show(key + ".both", double(both[c]) / cnt[c]);
    }

    const auto a = runExperiment(0.30, SEED + 1), b = runExperiment(0.30, SEED + 1);
    const auto d = runExperiment(0.30, SEED + 100);
    bool same = true, sums = true;
    for (int k = 0; k < RULE_COUNT; ++k) {
        same = same && a[k].fraud == b[k].fraud && a[k].missed == b[k].missed && a[k].falseAlarm == b[k].falseAlarm;
        sums = sums && a[k].fraud + a[k].normal == MESSAGES_PER_RUN && a[k].fraud == a[0].fraud;
    }
    show("run.sameSeed", same);
    show("run.sums", sums);
    show("run.fraud", a[0].fraud);
    show("run.otherSeedFraud", d[0].fraud);
}

// accuracy, bestRule: примеры, которые легко посчитать вручную.
void checkAccuracy() {
    show("acc.mixed", accuracy(makeResult(10, 90, 4, 5)));
    show("acc.perfect", accuracy(makeResult(10, 90, 0, 0)));
    show("acc.worst", accuracy(makeResult(10, 90, 10, 90)));
    show("acc.silent", accuracy(makeResult(10, 90, 10, 0)));

    const Result low = makeResult(50, 50, 20, 20), mid = makeResult(50, 50, 10, 20), high = makeResult(50, 50, 5, 5);
    show("best.last", bestRule({low, mid, high}, 0));
    show("best.middle", bestRule({low, high, mid}, 0));
    show("best.tie", bestRule({mid, mid, mid}, 0));
    show("best.secondShare", bestRule({high, low, low, low, high, low}, 1));
}

// expectedAccuracy, fraudProbability.
void checkTheory() {
    for (double p : {0.10, 0.30, 0.50})
        for (int k = 0; k < RULE_COUNT; ++k)
            show("exp." + pct(p, 0) + "." + std::to_string(k), expectedAccuracy(p, k));
    for (int u = 0; u <= 1; ++u)
        for (int l = 0; l <= 1; ++l)
            show("bayes." + std::to_string(u) + std::to_string(l), fraudProbability({u == 1, l == 1}, 0.20));
}

// pct, utf8Length, padRight, padLeft, writeCsv, writeBarChart.
void checkOutput() {
    show("pct.default", pct(0.1234));
    show("pct.0", pct(0.5, 0));
    show("pct.2", pct(0.90234, 2));
    show("utf8.abc", utf8Length("abc"));
    show("utf8.dolya", utf8Length("Доля"));
    show("utf8.dolyaBytes", std::string("Доля").size());
    show("utf8.empty", utf8Length(""));
    show("padRight", "[" + padRight("Доля", 7) + "]");
    show("padLeft", "[" + padLeft("Доля", 7) + "]");
    show("padLong", "[" + padRight("Правило", 3) + "]");

    std::vector<Result> results;
    for (int s = 0; s < (int)FRAUD_SHARES.size(); ++s) {
        const auto r = runExperiment(FRAUD_SHARES[s], SEED + (std::uint32_t)s);
        results.insert(results.end(), r.begin(), r.end());
    }
    const std::string csv = "check_tmp.csv", svg = "check_tmp.svg", bad = "no_such_folder/file";
    show("csv.ok", writeCsv(results, csv));
    show("csv.lines", countInFile(csv, "\n"));
    show("csv.bad", writeCsv(results, bad));
    show("svg.ok", writeBarChart(results, svg, "Проверка", "Пропуски", &Result::missed));
    show("svg.rects", countInFile(svg, "<rect"));
    show("svg.bad", writeBarChart(results, bad, "Проверка", "Пропуски", &Result::missed));
    std::remove(csv.c_str());
    std::remove(svg.c_str());
}
