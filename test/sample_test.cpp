#include "../src/textproc.h"
#include <cstdio>
#include <fstream>
#include <sstream>
using namespace tp;
static std::string rd(const char* p){std::ifstream f(p);std::stringstream s;s<<f.rdbuf();return s.str();}
struct R : JsonExtractor::Router { Sink* t; Sink* sinkFor(const std::string& k) override { return k=="extract"?t:nullptr; } };
int main(int c, char** v){
  std::string d=std::string(v[1]);
  DdgLiteParser p; for(unsigned char ch: rd((d+"/ddg-lite.html").c_str())) p.feed(ch);
  printf("ddg results=%zu\n", p.results.size());
  for(auto&r: p.results) printf(" - %s | %s | %.80s\n", r.title.c_str(), r.url.c_str(), r.snippet.c_str());
  StringSink out(2000000); WikiWriter w(&out); R r; r.t=&w; JsonExtractor j(&r);
  for(unsigned char ch: rd((d+"/wiki-extract.json").c_str())) j.feed(ch); w.finish();
  printf("wiki chars=%zu toc=%zu\n%.600s\n...\n", out.s.size(), w.toc.size(), out.s.c_str());
  for (auto& t: w.toc) printf("  [%s]\n", t.second.c_str());
}
