#pragma once
#include <QFutureWatcher>
#include <QtConcurrent>
#include <atomic>
#include <functional>
#include <memory>

namespace cad::ui {
// Unified async-search scheduling (refactor item 2): one place owns the cancel
// token, busy flag, watcher and result callback. The finished connection is made
// ONCE (in the ctor) and reads the current done_ callback, so repeated start()
// calls never accumulate duplicate handlers.
template<class T>
class SearchController {
public:
    using Job=std::function<T(std::function<bool()>)>;
    using Done=std::function<void(T)>;
    SearchController(){
        QObject::connect(&watcher_,&QFutureWatcher<T>::finished,&owner_,[this]{
            busy_=false;
            T result=watcher_.result();
            if(done_)done_(std::move(result));
        });
    }
    ~SearchController(){cancel();wait();}
    bool busy()const{return busy_;}
    void start(Job job,Done done){
        cancel();wait();
        done_=std::move(done);
        token_=std::make_shared<std::atomic_bool>(false);
        busy_=true;
        auto tok=token_;
        watcher_.setFuture(QtConcurrent::run([job,tok]{return job([tok]{return tok->load();});}));
    }
    void cancel(){if(token_)token_->store(true);}
    void wait(){if(watcher_.isRunning())watcher_.waitForFinished();}
    std::shared_ptr<std::atomic_bool> token()const{return token_;}
private:
    QObject owner_;
    QFutureWatcher<T> watcher_;
    std::shared_ptr<std::atomic_bool> token_;
    Done done_;
    bool busy_=false;
};
}