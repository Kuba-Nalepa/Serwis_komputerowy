# Temat projektu:
## Serwis komputerów

### Opis projektu:
W Krakowie znajduje się serwis komputerów dostępny w godzinach od Tp do Tk. Serwis obsługuje tylko komputery marek: A, E, I, O i U. Komputery marki Y są przyjmowane do serwisu pod warunkiem, że aktualnie nie ma w kolejce do naprawy komputerów marki U. Pozostałe marki -- z zakresu od A do Z (łącznie 26 różnych marek) nie są obsługiwane.

W serwisie znajduje się 4 stanowiska do naprawy komputerów, przy czym: na stanowisku 1 możliwa jest naprawa komputerów marki A i E, na stanowisku 2 możliwa jest naprawa komputerów marki I, na stanowisku 3 możliwa jest naprawa komputerów marki O, natomiast na stanowisku 4 możliwa jest naprawa tylko marek U i Y.

Klienci z komputerami (marki z zakresu A-Z) pojawiają się w serwisie w losowej chwili (nawet poza godzinami otwarcia) i są obsługiwani następujących zasad:
- Serwis obsługuje tylko komputery marek: A, E, I, O, U i Y;
- Komputery marki Y są przyjmowane do serwisu pod warunkiem, że aktualnie nie ma w kolejce do naprawy komputerów marki U;
- W danym dniu w serwisie mamy z góry określoną liczbę roboczogodzin przeznaczoną dla napraw na stanowiskach 1-4, po wyczerpaniu limitu pozostali klienci nie będą obsłużeni (komputery nie zostaną przyjęte do serwisu);
- Czas naprawy dla danej marki zależy od konkretnej marki i zakresu naprawy;
- Jeżeli klient przyjdzie poza godzinami pracy może czekać w kolejce (jeżeli usterka krytyczna – określić 3 takie naprawy) lub czas do otwarcia krótszy niż T1;
- Czas naprawy każdego z komputerów ustalany jest indywidualnie przez pracownika serwisu (obsługa klienta) - klient podaje zakres napraw – pracownik serwisu określa przybliżony czas naprawy oraz przewidywany koszt naprawy określony w oparciu o cennik (co najmniej 20 usług);
- Klient musi zaakceptować warunki naprawy (szacowany czas i kwotę) - ok. 5% klientów nie akceptuje warunków i odchodzi z serwisu bez naprawy;
- W ok. 20% przypadków podczas diagnostyki na stanowisku wychodzą dodatkowe usterki, kwalifikujące się do naprawy – technik IT przekazuje te informacje do pracownika serwisu, który komunikuje się z klientem i ustalają czy dodatkowe prace serwisowe mają być wykonane czy nie. Ok. 25% klientów nie zgadza się na rozszerzenie pierwotnego zakresu napraw. Rozszerzenie zakresu może (nie musi) wydłużyć czas naprawy;
- Po zakończeniu naprawy technik IT przekazuje do pracownika serwisu formularz z zakresem wykonanych napraw, pracownik serwisu ustala kwotę za usługę i informuje klienta o możliwości odbioru komputera;
- Klient po uiszczeniu opłaty w kasie odbiera komputer od pracownika serwisu i opuszcza serwis;

Stanowisko bezpośredniej obsługi klientów - pracownik serwisu - działa dodatkowo wg następujących reguł:
- W serwisie są 2 stanowiska obsługi klientów, zawsze działa min. 1 stanowisko;
- Jeżeli w kolejce stoi więcej niż K1 klientów (K1 >= 4) otwiera się drugie stanowisko obsługi. Drugie stanowisko zamyka się jeżeli liczba wszystkich klientów w kolejce jest mniejsza lub równa 4, zamyka się ta kasa w kolejce do której stoi w danym momencie mniej klientów, kasa która się zamyka ma obsłużyć ustawionych w kolejce klientów;
- Klienci ustawiają się w danej kolejce wg zasady „najkrótszej kolejki”;

Kierownik serwisu po wysłaniu sygnału1 (do technika IT) może zamknąć dowolne stanowisko napraw - jeżeli w momencie otrzymania sygnału technik IT był w trakcie naprawy komputera, kończy jego naprawę wg ustalonego spisu i zamyka stanowisko. Kolejne/oczekujące komputery - jeżeli to możliwe - zostają przekierowane na inne stanowiska.

Kierownik serwisu po wysłaniu sygnału2 (do technika IT) może przyspieszyć czas naprawy na danym stanowisku o 50% - próba kolejnego przyśpieszenia ma być ignorowana. Przyśpieszyć można tylko proces, który pracuje w trybie normalnym;

Kierownik serwisu po wysłaniu sygnału3 (do technika IT) może przywrócić czas naprawy na danym stanowisku do stanu pierwotnego - sygnał3 może być przyjęty tylko wtedy, gdy wcześniej proces otrzymał sygnał2;

Kierownik serwisu po wysłaniu sygnału4 (pożar) zamyka cały serwis- technicy IT, obsługa, kasa przerywają pracę, wszyscy opuszczają serwis;

Napisz programy kierownika, pracownika serwisu, technika IT, kasjera i klienta, które zagwarantują sprawną obsługę i korzystanie z serwisu zgodnie z regulaminem. Raport z przebiegu symulacji (logi) zapisać w pliku (plikach) tekstowym.