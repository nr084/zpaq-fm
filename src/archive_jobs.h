// UI owns the job list. A worker gets a private engine context, no Panel or
// console references. Keep progress and cancellation in the job itself.
static void refreshLocalPanel(Panel&, std::string_view focus = {});
struct ArchiveJob {
    fs::path archive, target;
    std::atomic<bool> cancel{false};
    std::atomic<int> percent{-1};
    std::future<bool> result;
    zfm::archive::Stats stats;
    bool writing=false;
    bool complete()const{
        return result.wait_for(std::chrono::milliseconds(0))==std::future_status::ready;
    }
    ~ArchiveJob(){cancel=true;if(result.valid())result.wait();}
};
static std::vector<std::unique_ptr<ArchiveJob>> jobs;
static bool queueJob(const fs::path& archive,const fs::path& destination,bool writing,
        std::function<bool(const zfm::archive::ExtractProgress&,zfm::archive::Stats&)> operation){
    if(!enabled("Background"))return false;
    auto path=fs::absolute(archive).lexically_normal();
    auto target=fs::absolute(destination).lexically_normal();
    bool warned=false;
    for(auto& task:jobs)if(!task->complete()){
        if((task->archive==path && (task->writing || writing)) || task->target==target)
            throw std::runtime_error(russian()?"Архив или каталог назначения уже занят":"Archive or destination is busy");
        if(!warned && enabled("BackgroundOpWarning") && !confirmDialog(russian()?"Фоновые задания":"Background jobs",
                russian()?"Запустить ещё одно задание?":"Start another job?"))return true;
        warned=true;
    }
    auto job=std::make_unique<ArchiveJob>();
    job->archive=path;job->target=target;job->writing=writing;
    auto init=zfm::archive::workerContext(path);
    job->result=std::async(std::launch::async,[init,task=job.get(),operation]{
        init();
        return operation([task](std::uint64_t done,std::uint64_t total){
            if(total)task->percent=std::min(99,int(100.0*done/total));
            return task->cancel.load();
        },task->stats);
    });
    jobs.push_back(std::move(job));
    return true;
}
static void finishJobs(Panel& left,Panel& right){
    for(size_t i=jobs.size();i>0;--i){
        if(!jobs[i-1]->complete())continue;
        auto job=std::move(jobs[i-1]);jobs.erase(jobs.begin()+i-1);
        auto ok=job->result.get();
        for(auto p:{&left,&right}){
            if(p->archive && p->archivePath==job->archive && job->writing){
                p->archivePrefix.clear();scan(*p);
            }else if(!p->archive && (p->cwd==job->target || p->cwd==job->target.parent_path()))
                refreshLocalPanel(*p);
        }
        if(!ok && !job->cancel)throw std::runtime_error((russian()?"Ошибка задания: ":"Job failed: ")+pathText(job->archive.filename()));
        if(ok && job->writing && enabled("CompressionBlockStats"))
            pauseMsg((russian()?"Блоков записано: ":"Blocks written: ")+std::to_string(job->stats.blocks));
    }
}
static void jobMenu(Panel& left,Panel& right){
    finishJobs(left,right);
    if(jobs.empty()){pauseMsg(russian()?"Нет активных заданий":"No active jobs");return;}
    std::vector<std::string> labels;
    for(auto& task:jobs){
        int n=task->percent;
        labels.push_back((n<0?std::string("…"):std::to_string(n)+"%")+
            (task->writing?"  +  ":"  →  ")+pathText(task->archive.filename()));
    }
    int i=zfm::console::select(russian()?"Фоновые задания":"Background jobs",labels,themePanel(),0,{},false,true);
    if(i>=0 && !jobs[i]->complete() && confirmDialog(russian()?"Отмена":"Cancel",russian()?"Отменить задание?":"Cancel this job?"))
        jobs[i]->cancel=true;
}
