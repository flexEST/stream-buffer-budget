#include <algorithm>
#include <charconv>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using I = long long;
struct Event { I at, id, duration, bytes; };
constexpr I MAX = 1000000000000LL;

I num(const std::string& s, I lo, I hi) {
    I n = 0;
    auto r = std::from_chars(s.data(), s.data()+s.size(), n);
    if (r.ec != std::errc{} || r.ptr != s.data()+s.size() || n < lo || n > hi)
        throw std::runtime_error("invalid integer: " + s);
    return n;
}

std::vector<Event> load(const char* name, I& count) {
    std::ifstream in(name);
    std::string s;
    auto line = [&] { if (!std::getline(in, s)) return false;
                      if (!s.empty() && s.back() == '\r') s.pop_back();
                      return true; };
    if (!line() || s != "at_ms,chunk,duration_ms,bytes")
        throw std::runtime_error("expected CSV header at_ms,chunk,duration_ms,bytes");
    std::vector<Event> es;
    std::map<I,std::pair<I,I>> specs;
    while(line()) {
        if(es.size() >= 100000) throw std::runtime_error("maximum 100000 arrival records");
        std::vector<std::string> cols;
        std::size_t begin = 0;
        while(true) {
            const auto j = s.find(',',begin);
            cols.push_back(s.substr(begin,j == std::string::npos ? j : j-begin));
            if(j==std::string::npos) break;
            begin=j+1;
        }
        if(cols.size()!=4) throw std::runtime_error("expected four CSV columns");
        Event e{num(cols[0],0,MAX),num(cols[1],0,99999),num(cols[2],1,MAX),num(cols[3],1,MAX)};
        auto [it, fresh] = specs.emplace(e.id, std::make_pair(e.duration,e.bytes));
        if(!fresh && it->second != std::make_pair(e.duration,e.bytes))
            throw std::runtime_error("conflicting retry metadata for chunk " + cols[1]);
        es.push_back(e);
    }
    count = specs.size();
    if(!count || specs.rbegin()->first!=count-1)
        throw std::runtime_error("chunk IDs must form a nonempty contiguous range from 0");
    std::stable_sort(es.begin(),es.end(),[](const Event& a,const Event& b){return a.at<b.at;});
    return es;
}

void replay(const std::vector<Event>& es, I count, I cap, I startup) {
    const I none = std::numeric_limits<I>::max();
    I now=0,next=0,bytes=0,peak=0,rejected=0,cancelled=0,duplicates=0,
      start=-1,doneAt=none,stallTotal=0,needed=std::min(startup,count),prefix=0;
    std::optional<I> stallAt;
    std::map<I,Event> held;
    // Fenwick tree keeps the cost of checking reclaimable space logarithmic.
    std::vector<I> occupancy(count+1);
    auto add = [&](I id, I delta) {
        for(I j=id+1;j<=count;j+=j&-j) occupancy[j]+=delta;
    };
    auto through = [&](I id) {
        I sum=0;
        for(I j=id+1;j>0;j-=j&-j) sum+=occupancy[j];
        return sum;
    };
    std::size_t i=0;
    auto arrivals = [&](const Event& e) {
        if(e.id<next || held.count(e.id)) { ++duplicates; return; }
        if(e.bytes>cap) { ++rejected; return; }
        // Make room only by evicting strictly later chunks. Check space first:
        // a failed admission must not discard currently available chunks.
        if(cap-bytes<e.bytes) {
            if(cap-through(e.id)<e.bytes) { ++rejected; return; }
            while(cap-bytes<e.bytes) {
                auto last=std::prev(held.end());
                prefix=std::min(prefix,last->first);
                bytes-=last->second.bytes; add(last->first,-last->second.bytes); held.erase(last); ++cancelled;
            }
        }
        held.emplace(e.id,e);add(e.id,e.bytes);bytes+=e.bytes;peak=std::max(peak,bytes);
        while(start<0 && held.count(prefix)) ++prefix;
    };
    std::cout << "scenario,cap_bytes,"<<cap<<",startup_chunks,"<<startup<<'\n';
    for(;;) {
        if(doneAt==now) doneAt=none;
        while(i<es.size() && es[i].at==now) arrivals(es[i++]);
        if(start<0 && prefix>=needed) start=now;
        if(start>=0 && doneAt==none) {
            if(next==count) break;
            auto it=held.find(next);
            if(it!=held.end()) {
                if(stallAt) {
                    stallTotal+=now-*stallAt;
                    std::cout<<"underflow,"<<*stallAt<<','<<now<<",chunk,"<<next<<'\n';
                    stallAt.reset();
                }
                doneAt=now+it->second.duration;
                bytes-=it->second.bytes;
                add(next,-it->second.bytes);
                held.erase(it); ++next;
            } else if(!stallAt) stallAt=now;
        }
        const I following=std::min(i<es.size()?es[i].at:none,doneAt);
        if(following==none) break;
        now=following;
    }
    const bool complete=next==count && doneAt==none;
    if(stallAt) {
        stallTotal+=now-*stallAt;
        std::cout<<"underflow,"<<*stallAt<<",open,chunk,"<<next<<'\n';
    }
    std::cout<<"summary,status,"<<(complete?"complete":start<0?"not_started":"incomplete")
             <<",start_ms,"<<start<<",end_ms,"<<now<<",stall_ms_observed,"<<stallTotal
             <<",played_chunks,"<<next<<",peak_bytes,"<<peak<<",rejected,"<<rejected
             <<",evicted,"<<cancelled<<",duplicates,"<<duplicates<<'\n';
}

int main(int argc,char** argv) {
    try {
        if(argc<3) throw std::runtime_error("usage: stream-buffer-budget TRACE.csv CAP_BYTES:STARTUP_CHUNKS [...]");
        I count=0;
        const auto es=load(argv[1],count);
        std::vector<std::pair<I,I>> configs;
        for(int i=2;i<argc;++i) {
            std::string s=argv[i];
            auto sep=s.find(':');
            if(sep==std::string::npos) throw std::runtime_error("scenario must be CAP_BYTES:STARTUP_CHUNKS");
            configs.emplace_back(num(s.substr(0,sep),1,MAX),num(s.substr(sep+1),1,100000));
        }
        for(auto [cap,startup]:configs) replay(es,count,cap,startup);
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 2; }
}
