// Blocks can arrive out of file order and one fragment can appear more than
// once. Retain only the edges of contiguous ranges for cross-block matches.
class SearchSink {
    struct Range {std::uint64_t end;std::string head,tail;};
    using Ranges=std::map<std::uint64_t,Range>;
    struct File {std::string name;Ranges ranges;bool found=false;};
    std::vector<File> files;
    const std::string& needle;
    const size_t edge;
    Range join(const Range& a,const Range& b,bool& hit)const{
        auto boundary=a.tail+b.head;
        hit=hit || boundary.find(needle)!=std::string::npos;
        auto tail=b.tail.size()==edge?b.tail:a.tail+b.tail;
        if(tail.size()>edge)tail.erase(0,tail.size()-edge);
        return {b.end,a.head.size()==edge?a.head:(a.head+b.head).substr(0,edge),std::move(tail)};
    }
public:
    explicit SearchSink(const std::string& query):needle(query),edge(query.size()-1){}
    size_t add(const std::string& name){
        files.push_back({name,{}});return files.size()-1;
    }
    void write(size_t id,std::uint64_t offset,const char* data,size_t n){
        auto& file=files.at(id);
        if(file.found || !n)return;
        if(std::string_view(data,n).find(needle)!=std::string_view::npos){
            file.found=true;file.ranges.clear();return;
        }
        size_t k=std::min(n,edge);
        Range chunk{offset+n,std::string(data,k),std::string(data+n-k,k)};
        auto& spans=file.ranges;
        auto next=spans.lower_bound(offset);
        if(next!=spans.begin()){
            auto prev=std::prev(next);
            if(prev->second.end==offset){
                chunk=join(prev->second,chunk,file.found);
                offset=prev->first;spans.erase(prev);
            }
        }
        if(next!=spans.end() && next->first==chunk.end){
            chunk=join(chunk,next->second,file.found);spans.erase(next);
        }
        if(file.found)spans.clear();
        else spans.emplace(offset,std::move(chunk));
    }
    std::vector<std::string> results()const{
        std::vector<std::string> hits;
        for(auto& file:files)if(file.found)hits.push_back(file.name);
        return hits;
    }
};
