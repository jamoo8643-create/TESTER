// Pocket Reader - Wikipedia, web search, saving web pages and Ask AI.
#pragma once
#include <Arduino.h>

namespace online {

void wikipedia();                                  // search box -> results -> article card
void openWikiTitle(const String& title, const String& lang = "");
void webSearch();
void askAI();

// Downloads a web page as readable text into /reader/web. Used by web search
// and by the phone upload page.
bool saveWebPage(const String& url, String& outPath, String& title, String& err);
// Downloads a Wikipedia article into /reader/wiki (returns the file path).
bool saveWikiArticle(const String& title, const String& lang, String& outPath, String& err);

}  // namespace online
