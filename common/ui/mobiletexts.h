#pragma once

#include <cstring>

namespace Mobile {

/// The languages of the settings of OpenGothic (the panel of the touch controls): the button in its corner switches them.
/// The texts are drawn with the font of the system (Roboto), not with the fonts of the game: Polish and Cyrillic letters work with
/// any version of the game.
enum Language : int { English = 0, Polish = 1, Russian = 2, LanguageCount = 3 };

/// the text of the settings in the language, the English text is the key ("Rain" -> "Deszcz"); an unknown text stays English
inline const char* text(int lang, const char* en) {
  struct Entry { const char* en; const char* pl; const char* ru; };
  static const Entry table[] = {
    {"G1 magic barrier", "Magiczna bariera G1", "Магический барьер G1"},
    {"Dialogue text size", "Rozmiar tekstu dialogów", "Размер текста диалогов"},
    {"Drag to move, tap to resize, hold to hide", "Przesuń, dotknij by skalować, przytrzymaj by ukryć", "Перетащите, нажмите для размера, удерживайте для скрытия"},
    {"Exploration layout", "Układ eksploracji", "Раскладка исследования"},
    {"Combat layout", "Układ walki", "Боевая раскладка"},
    {"Button opacity", "Widoczność przycisków", "Прозрачность кнопок"},
    {"Button size",          "Rozmiar przycisków",     "Размер кнопок"},
    {"3D resolution",        "Rozdzielczość 3D",       "Разрешение 3D"},
    {"Shadow quality",       "Jakość cieni",           "Качество теней"},
    {"SSAO effects",         "Efekty SSAO",            "Эффекты SSAO"},
    {"FPS limit",            "Limit FPS",              "Ограничение FPS"},
    {"Joystick deadzone",    "Martwa strefa gałki",    "Мёртвая зона стика"},
    {"Camera sensitivity",   "Czułość kamery",         "Чувствительность камеры"},
    {"Vibration",            "Wibracje",               "Вибрация"},
    {"GUI scale",            "Skala interfejsu",       "Масштаб интерфейса"},
    {"Fast forward",         "Przyspieszenie",         "Ускорение"},
    {"HP/Mana numbers",      "Liczby HP/many",         "Числа HP/маны"},
    {"XP counter",           "Licznik PD",             "Счётчик опыта"},
    {"Step buttons",         "Przyciski kroku",        "Кнопки шага"},
    {"Auto lock",            "Auto namierzanie",       "Автозахват"},
    {"Auto lock on weapon draw","Namierzanie po dobyciu broni","Захват цели при оружии"},
    {"Water reflections",    "Odbicia w wodzie",       "Отражения в воде"},
    {"Gamepad movement",     "Ruch na padzie",         "Движение на геймпаде"},
    {"Touch buttons with a gamepad", "Przyciski przy padzie", "Кнопки при геймпаде"},
    {"shown",                "widoczne",               "показаны"},
    {"hide by themselves",   "same się chowają",       "скрываются сами"},
    {"never",                "nigdy",                  "никогда"},
    {"Rain",                 "Deszcz",                 "Дождь"},
    {"Wet ground",           "Mokra ziemia",           "Мокрая земля"},
    {"Edit HUD layout",      "Układ przycisków",       "Расположение кнопок"},
    {"Mods",                 "Mody",                   "Моды"},
    {"ON",                   "WŁ.",                    "ВКЛ."},
    {"OFF",                  "WYŁ.",                   "ВЫКЛ."},
    {"Touch style",          "Jak dotyk",              "Как касание"},
    {"Diagonal",             "Po skosie",              "По диагонали"},
    {"sky only",             "tylko niebo",            "только небо"},
    {"light",                "lekki",                  "слабый"},
    {"normal",               "zwykły",                 "обычный"},
    {"heavy",                "ulewa",                  "ливень"},
    {"darker only",          "tylko ciemniejsza",      "только темнее"},
    {"reflections",          "odbicia",                "отражения"},
    {"GRAPHICS",             "GRAFIKA",                "ГРАФИКА"},
    {"INTERFACE",            "INTERFEJS",              "ИНТЕРФЕЙС"},
    {"CONTROLS",             "STEROWANIE",             "УПРАВЛЕНИЕ"},
    {"SYSTEM",               "SYSTEM",                 "СИСТЕМА"},
    {"Game in the background","Gra w tle",             "Игра в фоне"},
    };
  if(lang==English)
    return en;
  for(auto& e:table)
    if(std::strcmp(e.en,en)==0)
      return lang==Polish ? e.pl : e.ru;
  return en;
  }

/// the label of the button of the language: the language that is shown now
inline const char* languageLabel(int lang) {
  return lang==Polish ? "PL" : lang==Russian ? "RU" : "EN";
  }

}
