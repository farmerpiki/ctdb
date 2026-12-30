#include <print>
#include <ctdb/group_commit.hpp>
#include <ctdb/uring.hpp>
#include <ctdb/uring_batch.hpp>
#include <chrono>
#include <thread>
#include <optional>
#include <cstdio>
#include <cstdlib>
using T=ctdb::sql::create_table<"CREATE TABLE items (id INTEGER PRIMARY KEY, value INTEGER NOT NULL)">;
using DB=ctdb::transactional_database<ctdb::sql::catalog<T>,4096,2048>;
using Service=ctdb::group_commit<DB,64,32>;
void require(auto const& v){if(!bool(v)){std::print(stderr, "group benchmark failed\n");std::exit(1);}}
struct Meter : ctdb::storage_io {
    ctdb::storage_io& io; unsigned barriers{};std::uint64_t bytes{};
    explicit Meter(ctdb::storage_io& backend):io(backend){}
    void begin_batch() noexcept override{io.begin_batch();}
    int end_batch() noexcept override{return io.end_batch();}
    ssize_t write_at(int fd,void const* p,size_t n,off_t off) noexcept override{auto written=io.write_at(fd,p,n,off);if(written>0)bytes+=written;return written;}
    int sync(int fd,bool dir) noexcept override{if(!dir)++barriers;return io.sync(fd,dir);}
};
ctdb::status insert(int const& id,Service::transaction& tx) noexcept {return tx.insert<"items">(T::row_type{id,id});}
int main(int argc,char**argv){
    if(argc<2 || argc>4) {std::println(stderr, "Usage: {} DIRECTORY [reserved|growth [ROTATION]]",argv[0]);return 2;}
    bool growth=argc>=3 && std::string_view(argv[2])=="growth";
    if(argc>=3 && !growth && std::string_view(argv[2])!="reserved") {std::println(stderr, "Invalid growth mode");return 2;}
    unsigned rotation{};
    if(argc==4) {
        std::string_view text=argv[3];
        auto const parsed=std::from_chars(text.data(),text.data()+text.size(),rotation);
        if(parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size()) {std::println(stderr, "Invalid rotation: {}",text);return 2;}
    }
    char directory[4096],path[4096];
    if(!ctdb::detail::disk::c_string(directory,{argv[1],"/ctdb-groups-XXXXXX"}) ||
       !ctdb::detail::disk::c_string(path,{directory,"/wal"})) {std::println(stderr, "Benchmark directory too long or invalid");return 2;}
    require(::mkdtemp(directory));
    require(ctdb::detail::disk::c_string(path,{directory,"/wal"}));
    ctdb::posix_data_io posix;ctdb::uring_io ring;require(ring.initialize()==0);ctdb::uring_batch_io<> parallel;require(parallel.initialize()==0);
    for(unsigned order:{0u,1u,2u}) for(unsigned window:{1u,32u}) for(unsigned step=0;step<(growth?2u:1u);++step){
        unsigned backend=(order+rotation%3)%3,strategy=growth?(step+rotation%2)%2:0;
        parallel.reset_statistics();
        ctdb::storage_io* backends[]{&posix,&ring,&parallel};
        Meter meter(*backends[backend]);
        double elapsed{};unsigned barriers{};std::uint64_t file_bytes{};
        auto links_before=parallel.linked_dependencies(),reorders_before=parallel.reordered_links(),waits_before=parallel.dependency_waits();
        {
            Service service(meter,{.preallocate_bytes=growth?8192u:16*1024*1024u,.preallocate_ahead_bytes=strategy?8192u:0u});require(service.create(path));meter.barriers=0;meter.bytes=0;
            std::array<int,1024> ids{};std::array<std::optional<Service::request>,1024> requests;
            for(int i=0;i<1024;++i){ids[i]=i;requests[i].emplace(std::cw<insert>,ids[i]);}
            std::thread worker([&]{service.run();});
            auto start=std::chrono::steady_clock::now();
            for(unsigned i=0;i<1024;i+=window){
                for(unsigned j=0;j<window;++j)require(service.submit(*requests[i+j]));
                for(unsigned j=0;j<window;++j)require(requests[i+j]->wait());
            }
            elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
            service.stop();worker.join();barriers=meter.barriers;
        }
        {DB recovered;require(recovered.open(path));file_bytes=recovered.wal_file_bytes();require(recovered.committed_sequence()==1024);require(recovered.get_table<"items">().size()==1024);for(int i=0;i<1024;++i)require(recovered.get_table<"items">().with_key(i,[&](auto row){require(row.value==i);}));}
        std::print("backend={} window={} transactions=1024 barriers={} tx_per_barrier={:.2f} elapsed_ms={:.3f} tx_per_s={:.1f} amortized_us={:.3f} strategy={} written_bytes={} file_bytes={}\n", backend==0?"fdatasync":backend==1?"uring_sequential":"uring_parallel",window,barriers,1024.0/barriers,elapsed*1000,1024/elapsed,elapsed*1e6/1024,strategy?"staggered":"on_demand",static_cast<unsigned long long>(meter.bytes),static_cast<unsigned long long>(file_bytes));
        if(backend==2)std::print("parallel_peak_outstanding={} links={} reordered={} dependency_waits={}\n", parallel.peak_outstanding_writes(),parallel.linked_dependencies()-links_before,parallel.reordered_links()-reorders_before,parallel.dependency_waits()-waits_before);
        require(::unlink(path)==0);
    }
    require(::rmdir(directory)==0);
}
