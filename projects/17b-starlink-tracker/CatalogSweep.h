#pragma once

// All indices must be visited before any is revisited. Refresh work starts only
// after the completed map has been displayed for the configured pause.
struct CatalogSweep {
    unsigned size=0,cursor=0,passes=0;
    double epoch=0,finishedAt=0;
    bool running=false;
    void reset(unsigned n) {size=n;cursor=0;passes=0;epoch=0;finishedAt=0;running=false;}
    bool ready(double now,double pause) const {
        return size && (running || passes==0 || now<finishedAt || now-finishedAt>=pause);
    }
    void start(double now) {cursor=0;epoch=now;running=true;}
    int next() {return running && cursor<size ? int(cursor++) : -1;}
    void finish(double now) {running=false;finishedAt=now;passes++;}
};
