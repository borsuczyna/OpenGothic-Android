# Klawiatura i mysz na Androidzie (Bluetooth, USB, Samsung DeX)

Tylko silnik OpenGothic (Gothic, Gothic II, Kroniki, mody). New Balance (`nb/`) i Gothic 3 (`g3/`) mają własną obsługę.

- Pierwszy klawisz albo ruch myszy **chowa sterowanie dotykowe** (przyciski gry, drążek, klawiaturę ekranową). Zostaje pasek
  skrótów 1–0 oraz przyciski menu i ekwipunku, które klika się myszą. **Dotknięcie ekranu przywraca** sterowanie; ten dotyk
  niczego jeszcze nie naciska. Po dotyku klawiatura chowa przyciski dopiero po 10 s, mysz po 1 s (gra klawiaturą i palcem naraz).
- W grze system chowa kursor i oddaje grze same ruchy myszy (pointer capture, Android 8+), w menu kursor wraca.

| Wejście | Gra | Menu, dialogi, ekwipunek |
| --- | --- | --- |
| ruch myszy | kamera (czułość: „Camera sensitivity”) | kursor |
| lewy przycisk | akcja, atak | wybór |
| prawy przycisk | blok | wstecz |
| środkowy przycisk | broń | – |
| kółko | przybliżenie kamery | góra / dół |
| W S A D, strzałki | ruch, kroki w bok, obrót | wybór |
| lewy Ctrl, E | akcja | |
| lewy Alt, prawy Ctrl | skok | |
| Spacja | broń | |
| Delete / Page Down | cios w lewo / w prawo | |
| Q, End | blok | |
| Shift | chód | |
| C, X | skradanie | |
| T | cel | |
| Tab, B, L / N, M, Esc | ekwipunek, postać, dziennik, mapa, menu | |
| 1–0 | pasek skrótów | |
| F5 | szybki zapis | |

W polu tekstowym (nazwa zapisu) klawisze piszą litery, polskie z prawym Alt.

Kod: `common/ui/mousemodel.{h,cpp}` (bez Androida), `Controller::onMouse` / `onInput` w `common/utils/androidinput.cpp`,
`PointerCapture.java`. Test:

```
c++ -std=c++17 -I common android/tests/mouse_test.cpp common/ui/mousemodel.cpp common/ui/mobilecontrolsmodel.cpp && ./a.out
```

**Nie sprawdzone na prawdziwym DeX-ie ani z prawdziwą myszą.**
