#include <iostream>
#include <thread>
#include <mutex>
#include <vector>
#include <chrono>
#include <atomic>
#include <string>
#include <iomanip>
#include <condition_variable>
#include <random>
#include <algorithm>
#include <fstream>
#include <sstream>


const int LICZBA_FILOZOFOW = 5;

enum StanFilozofa { MYSLI, GLODNY, JE };
std::string napisy_stanow[] = { "MYSLI ", "GLODNY", "JE    " };

struct DaneWizualizacji {
    std::atomic<StanFilozofa> stan;
    std::atomic<int> ile_zjadl;
    std::atomic<long long> laczny_czas_oczekiwania;
};
DaneWizualizacji wizualizacja[LICZBA_FILOZOFOW];

std::mutex widelce_mutex[LICZBA_FILOZOFOW];
std::atomic<bool> czy_dzialac(true);

void wyczysc_konsole() {
#ifdef _WIN32
    std::system("cls");
#else
    std::cout << "\033[H\033[J";
#endif
}

void symuluj_czynnosc(int min_ms, int max_ms) {
    static thread_local std::mt19937 gen(std::hash<std::thread::id>{}(std::this_thread::get_id()));
    std::uniform_int_distribution<int> dist(min_ms, max_ms);
    std::this_thread::sleep_for(std::chrono::milliseconds(dist(gen)));
}

class StrategiaBazowa {
public:
    virtual void pobierz_posilek(int id_filozofa, int id_lewego, int id_prawego) = 0;
    virtual std::string pobierz_nazwe() = 0;
    virtual ~StrategiaBazowa() = default;
};

// === STRATEGIA NAIWNA ===
class StrategiaNaiwna : public StrategiaBazowa {
public:
    void pobierz_posilek(int id, int lewy, int prawy) override {
        widelce_mutex[lewy].lock();
        // Symulacja ryzyka deadlocka
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        widelce_mutex[prawy].lock();

        wizualizacja[id].stan = JE;
        wizualizacja[id].ile_zjadl++;
        symuluj_czynnosc(500, 1000);

        widelce_mutex[prawy].unlock();
        widelce_mutex[lewy].unlock();
    }
    std::string pobierz_nazwe() override { return "Naiwna"; }
};

// === STRATEGIA HIERARCHICZNA ===
class StrategiaHierarchiczna : public StrategiaBazowa {
public:
    void pobierz_posilek(int id, int lewy, int prawy) override {
        int pierwszy_id = std::min(lewy, prawy);
        int drugi_id = std::max(lewy, prawy);

        widelce_mutex[pierwszy_id].lock();
        widelce_mutex[drugi_id].lock();

        wizualizacja[id].stan = JE;
        wizualizacja[id].ile_zjadl++;
        symuluj_czynnosc(500, 1000);

        widelce_mutex[drugi_id].unlock();
        widelce_mutex[pierwszy_id].unlock();
    }
    std::string pobierz_nazwe() override { return "Hierarchiczna"; }
};

// === STRATEGIA ARBITRA ===
class StrategiaArbitra : public StrategiaBazowa {
    struct Semafor {
        std::mutex mtx;
        std::condition_variable cv;
        int licznik;
        Semafor(int n) : licznik(n) {}
        void acquire() {
            std::unique_lock<std::mutex> lock(mtx);
            cv.wait(lock, [this] { return licznik > 0; });
            licznik--;
        }
        void release() {
            std::lock_guard<std::mutex> lock(mtx);
            licznik++;
            cv.notify_one();
        }
    };
    Semafor kelner;
public:
    StrategiaArbitra() : kelner(LICZBA_FILOZOFOW - 1) {}
    void pobierz_posilek(int id, int lewy, int prawy) override {
        kelner.acquire();
        widelce_mutex[lewy].lock();
        widelce_mutex[prawy].lock();

        wizualizacja[id].stan = JE;
        wizualizacja[id].ile_zjadl++;
        symuluj_czynnosc(500, 1000);

        widelce_mutex[prawy].unlock();
        widelce_mutex[lewy].unlock();
        kelner.release();
    }
    std::string pobierz_nazwe() override { return "Arbitra"; }
};

// === STRATEGIA MONITORA ===
class StrategiaMonitora : public StrategiaBazowa {
    std::mutex monitor_lock;
    std::condition_variable moze_jesc[LICZBA_FILOZOFOW];

    void sprawdz_czy_moze_jesc(int id) {
        int lewy_sasiad = (id + LICZBA_FILOZOFOW - 1) % LICZBA_FILOZOFOW;
        int prawy_sasiad = (id + 1) % LICZBA_FILOZOFOW;

        if (wizualizacja[id].stan == GLODNY &&
            wizualizacja[lewy_sasiad].stan != JE &&
            wizualizacja[prawy_sasiad].stan != JE) {

            wizualizacja[id].stan = JE;
            moze_jesc[id].notify_one();
        }
    }

public:
    void pobierz_posilek(int id, int lewy, int prawy) override {
        {
            std::unique_lock<std::mutex> lock(monitor_lock);
            wizualizacja[id].stan = GLODNY;
            sprawdz_czy_moze_jesc(id);
            while (wizualizacja[id].stan != JE) {
                moze_jesc[id].wait(lock);
            }
        }

        wizualizacja[id].ile_zjadl++;
        symuluj_czynnosc(500, 1000);

        {
            std::lock_guard<std::mutex> lock(monitor_lock);
            wizualizacja[id].stan = MYSLI;
            int lewy_sasiad = (id + LICZBA_FILOZOFOW - 1) % LICZBA_FILOZOFOW;
            int prawy_sasiad = (id + 1) % LICZBA_FILOZOFOW;
            sprawdz_czy_moze_jesc(lewy_sasiad);
            sprawdz_czy_moze_jesc(prawy_sasiad);
        }
    }
    std::string pobierz_nazwe() override { return "Monitora"; }
};

void watek_filozofa(int id, StrategiaBazowa* strategia) {
    int lewy_widelec = id;
    int prawy_widelec = (id + 1) % LICZBA_FILOZOFOW;

    while (czy_dzialac) {
        wizualizacja[id].stan = MYSLI;
        symuluj_czynnosc(500, 1000);

        wizualizacja[id].stan = GLODNY;
        auto start = std::chrono::steady_clock::now();

        strategia->pobierz_posilek(id, lewy_widelec, prawy_widelec);

        auto koniec = std::chrono::steady_clock::now();
        long long czas_trwania = std::chrono::duration_cast<std::chrono::milliseconds>(koniec - start).count();

        // Szacunkowy czas jedzenia to średnio 750ms (500-1000).
        // Odejmujemy go, by uzyskać przybliżony czas oczekiwania na widelce.
        // Jeśli czas trwania jest dziwnie krótki (rzadkość), wpisujemy 0.
        long long czekanie = (czas_trwania > 750) ? (czas_trwania - 750) : 0;

        wizualizacja[id].laczny_czas_oczekiwania += czekanie;
    }
}

void watek_wyswietlania(std::string nazwa_strategii) {
    auto start_prog = std::chrono::steady_clock::now();
    while (czy_dzialac) {
        wyczysc_konsole();
        auto teraz = std::chrono::steady_clock::now();
        double czas_s = std::chrono::duration<double>(teraz - start_prog).count();

        std::cout << "=== SYMULACJA: " << nazwa_strategii << " ===\n";
        std::cout << "Czas: " << std::fixed << std::setprecision(1) << czas_s << "s\n\n";
        std::cout << "+----+----------+---------+------------------+\n";
        std::cout << "| ID | STAN     | POSIŁKI | CZAS OCZEKIWANIA |\n";
        std::cout << "+----+----------+---------+------------------+\n";

        for (int i = 0; i < LICZBA_FILOZOFOW; i++) {
            StanFilozofa s = wizualizacja[i].stan;
            std::string kolor = "\033[0m";
            if (s == JE) kolor = "\033[32m";
            else if (s == GLODNY) kolor = "\033[31m";

            std::cout << "| " << i << "  | "
                      << kolor << std::left << std::setw(8) << napisy_stanow[s] << "\033[0m"
                      << " | " << std::setw(7) << wizualizacja[i].ile_zjadl
                      << " | " << std::setw(16) << wizualizacja[i].laczny_czas_oczekiwania << " |\n";
        }
        std::cout << "+----+----------+---------+------------------+\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
}

void uruchom_test_csv() {
    int wybor_strat, liczba_tur, czas_tury_s;

    std::cout << "\n=== KONFIGURACJA TESTU ===\n";
    std::cout << "Wybierz strategie do przetestowania:\n";
    std::cout << "1. Naiwna\n2. Hierarchiczna\n3. Arbitra\n4. Monitora\nWybor: ";
    std::cin >> wybor_strat;

    std::cout << "Podaj liczbe tur pomiarowych (np. 5): ";
    std::cin >> liczba_tur;

    std::cout << "Podaj czas trwania jednej tury w sekundach (np. 60): ";
    std::cin >> czas_tury_s;

    StrategiaBazowa* strategia = nullptr;
    if (wybor_strat == 1) strategia = new StrategiaNaiwna();
    else if (wybor_strat == 2) strategia = new StrategiaHierarchiczna();
    else if (wybor_strat == 3) strategia = new StrategiaArbitra();
    else strategia = new StrategiaMonitora();

    std::string nazwa_pliku = "wyniki_" + strategia->pobierz_nazwe() + ".csv";
    std::replace(nazwa_pliku.begin(), nazwa_pliku.end(), ' ', '_');

    std::ofstream plik(nazwa_pliku);

    plik << "Tura";
    for(int i=0; i<LICZBA_FILOZOFOW; i++) {
        plik << ",F" << i << "_Posilki,F" << i << "_CzasWait_ms";
    }
    plik << ",Suma_Posilkow,Sredni_Czas_Oczekiwania_Systemu\n";

    std::cout << "\nRozpoczynam testowanie... Wyniki beda w: " << nazwa_pliku << "\n";

    for (int tura = 1; tura <= liczba_tur; tura++) {
        std::cout << "Tura " << tura << "/" << liczba_tur << " w toku... " << std::flush;

        for(int i=0; i<LICZBA_FILOZOFOW; i++) {
            wizualizacja[i].stan = MYSLI;
            wizualizacja[i].ile_zjadl = 0;
            wizualizacja[i].laczny_czas_oczekiwania = 0;
        }
        czy_dzialac = true;

        std::vector<std::thread> watki;
        for(int i=0; i<LICZBA_FILOZOFOW; i++) {
            watki.emplace_back(watek_filozofa, i, strategia);
        }

        std::this_thread::sleep_for(std::chrono::seconds(czas_tury_s));

        czy_dzialac = false;

        for(auto& t : watki) {
            if(t.joinable()) t.join();
        }

        long long suma_posilkow = 0;
        long long suma_czasow = 0;

        plik << tura;
        for(int i=0; i<LICZBA_FILOZOFOW; i++) {
            int p = wizualizacja[i].ile_zjadl;
            long long czas_caly = wizualizacja[i].laczny_czas_oczekiwania;
            double sredni_czas_filozofa = (p > 0) ? (double)czas_caly / p : 0.0;

            plik << "," << p << "," << std::fixed << std::setprecision(2) << sredni_czas_filozofa;

            suma_posilkow += p;
            suma_czasow += czas_caly;
        }

        double sredni_czas_globalny = (suma_posilkow > 0) ? (double)suma_czasow / suma_posilkow : 0.0;
        plik << "," << suma_posilkow << "," << sredni_czas_globalny << "\n";

        std::cout << "Zakonczona. Suma posilkow: " << suma_posilkow << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    plik.close();
    delete strategia;
    std::cout << "\nTest zakonczony. Dane zapisane.\n";
}

int main() {
    std::cout << "=== SYSTEM SYMULACJI UCZTUJACYCH FILOZOFOW ===\n";
    std::cout << "1. Uruchom symulacje wizualna (standardowa)\n";
    std::cout << "2. Uruchom TRYB TESTOWY (generowanie CSV)\n";
    std::cout << "Wybierz opcje: ";

    int opcja;
    std::cin >> opcja;

    if (opcja == 2) {
        uruchom_test_csv();
    } else if (opcja == 1) {
        std::cout << "\nWybierz strategie:\n";
        std::cout << "1. Naiwna\n2. Hierarchiczna\n3. Arbitra\n4. Monitora\nWybor: ";
        int wybor;
        std::cin >> wybor;

        StrategiaBazowa* strategia = nullptr;
        if (wybor == 1) strategia = new StrategiaNaiwna();
        else if (wybor == 2) strategia = new StrategiaHierarchiczna();
        else if (wybor == 3) strategia = new StrategiaArbitra();
        else strategia = new StrategiaMonitora();

        for(int i=0; i<LICZBA_FILOZOFOW; i++) {
            wizualizacja[i].stan = MYSLI;
            wizualizacja[i].ile_zjadl = 0;
            wizualizacja[i].laczny_czas_oczekiwania = 0;
        }

        std::vector<std::thread> watki;
        std::thread gui(watek_wyswietlania, strategia->pobierz_nazwe());

        for(int i=0; i<LICZBA_FILOZOFOW; i++) {
            watki.emplace_back(watek_filozofa, i, strategia);
        }

        gui.join();
        for(auto& t : watki) t.join();
        delete strategia;
    }

    return 0;
}