#pragma once
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstddef>

namespace lookout::folders {
inline constexpr char home[]="/Lookout", drives[]="/Lookout/Drives", logs[]="/Lookout/Logs";
inline constexpr int firstFolderId=1000; // Saved/upload selections 0..999 identify legacy root recordings.
inline constexpr const char* logFolders[]={"Alerts","Scan journals",nullptr,"Coverage",nullptr,"Nodes","Clients","Channels","Captures"};
inline bool join(char* out,size_t room,const char* parent,const char* name) {
    if(!name[0] || std::strchr(name,'/') || !std::strcmp(name,".") || !std::strcmp(name,".."))return false;
    int n=std::snprintf(out,room,"%s/%s",std::strcmp(parent,"/")?parent:"",name);
    return n>=0 && static_cast<size_t>(n)<room;
}
inline int driveNumber(const char* name) {
    if(std::strncmp(name,"Drive ",6) || std::strlen(name+6)!=3 || std::strspn(name+6,"0123456789")!=3)return -1;
    return std::atoi(name+6);
}
inline void driveDir(char* out,size_t room,int n) {std::snprintf(out,room,"%s/Drive %03d",drives,n);}
inline int folderId(const char* path) {
    if(std::strncmp(path,drives,sizeof drives-1) || path[sizeof drives-1]!='/')return -1;
    const int n=driveNumber(path+sizeof drives);
    return n<0?-1:n+firstFolderId;
}
inline void recordingPath(char* out,size_t room,int id,bool track,bool marks=false) {
    if(id>=firstFolderId)std::snprintf(out,room,"%s/Drive %03d/%s",drives,id-firstFolderId,track?"Track.gpx":marks?"Sightings.upl":"Sightings.csv");
    else std::snprintf(out,room,"/%s_%03d.%s",track?"lookout_track":"lookout_wardrive",id,track?"gpx":marks?"upl":"csv");
}
}
