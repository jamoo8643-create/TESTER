#include "../src/textproc.h"
#include <cstdio>
#include <cstring>
using namespace tp;
struct R : JsonExtractor::Router { StringSink a{100000}, b; Sink* sinkFor(const std::string& k) override { if(k=="extract")return &a; if(k=="[]title"||k=="title") return &b; return nullptr;} void endValue(const std::string&) override { b.put('|'); } };
int main(){
  R r; JsonExtractor j(&r);
  const char* js = "{\"batchcomplete\":\"\",\"query\":{\"pages\":{\"1\":{\"title\":\"Caf\\u00e9 \\ud83d\\ude00x\",\"extract\":\"Line one \\u2014 \xe2\x80\x9cq\xe2\x80\x9d na\xc3\xafve.\\n\\n\\n== History ==\\nOld \\\"stuff\\\".\\n== See also ==\\nzzz\",\"n\":[1,2,{\"title\":\"x\"}]}}}}";
  j.feed(js, strlen(js));
  printf("title=[%s]\n", r.b.s.c_str());
  StringSink w(100000); WikiWriter ww(&w); for(char c: r.a.s) ww.put(c); ww.finish();
  printf("wiki=[%s] toc=%zu\n", w.s.c_str(), ww.toc.size());
  StringSink h(100000); HtmlToText ht(&h);
  const char* html = "<!doctype html><html><head><title>My &amp; Page</title><style>p{a:b}</style><script>if(a<b){x='</p>'}</script></head><body><nav><ul><li>Home</li></ul></nav><div class=\"main\"><h1>Hello</h1><p>Some\n   text &mdash; <b>bold</b> &#8217;s &nbsp;caf&eacute; &#x263A; 3 < 4</p><!-- c --><ul><li>one</li><li>two</li></ul><div class='cookie-banner'><div>accept</div></div><p>End</p></div><footer>foot</footer></body></html>";
  for (const char* p=html; *p; p++) ht.feed(*p);
  printf("title=[%s]\nhtml=[%s]\n", ht.title.c_str(), h.s.c_str());
  DdgLiteParser d;
  const char* dd = "<table><tr><td>1.&nbsp;</td><td><a rel=\"nofollow\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fen.wikipedia.org%2Fwiki%2FMoon&amp;rut=abc\" class='result-link'>Moon - <b>Wikipedia</b></a></td></tr><tr><td></td><td class='result-snippet'>The <b>Moon</b> is Earth&#x27;s only natural satellite.</td></tr><tr><td><a href=\"https://duckduckgo.com/y.js?ad\" class='result-link'>Ad</a></td></tr><tr><td><a rel=\"nofollow\" href=\"https://nasa.gov/moon\" class='result-link'>NASA</a></td></tr></table>";
  for (const char* p=dd; *p; p++) d.feed(*p);
  for (auto& r: d.results) printf("R: [%s] [%s] [%s]\n", r.title.c_str(), r.url.c_str(), r.snippet.c_str());
}
