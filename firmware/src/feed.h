#pragma once
#include <Arduino.h>

#include <vector>

// Сообщения Повітряних сил ЗСУ с публичной страницы Telegram-канала (t.me/s/kpszsu):
// тип цели и направление словами («Реактивний БпЛА з Кіровоградщини на Вінниччину…»).
struct FeedMsg {
  time_t t = 0;        // UTC
  String text;         // без эмодзи и разметки
  uint16_t kinds = 0;  // KindBit по ключевым словам
  bool rel = false;    // упоминает вашу область (заполняет интерфейс)
};

struct Feed {
  bool ok = false;
  time_t updated = 0;
  std::vector<FeedMsg> msgs;  // от новых к старым
};

bool fetchFeed(Feed& out);

// Строчные буквы для кириллицы и латиницы (UTF-8)
String utf8Lower(const String& s);
