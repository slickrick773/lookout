// Read a journal's files at the desk with Skateboard's strict reader and say
// what each window is worth. Give the files in name order.
//
//     make journal-read
//     build/read-journal lookout_journal_000.txt lookout_journal_001.txt
//
// SEALED: the window's close record was written and everything in it reads
// back consistent. UNSEALED: it was open when the writing stopped. TORN and
// REJECTED: not to be used; the reason is given. None of these says anything
// about what the radio missed, and no window is ever "verified".
#include "skateboard/core/journal.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
using skateboard::core::JournalReader;
int main(int argc,char** argv) {
    if(argc<2){std::fprintf(stderr,"usage: read-journal FILE...\n");return 2;}
    JournalReader reader;
    for(int i=1;i<argc;++i) {
        std::ifstream in(argv[i],std::ios::binary);
        if(!in){std::fprintf(stderr,"cannot read %s\n",argv[i]);return 2;}
        const std::string bytes((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
        reader.beginFile();reader.feed(bytes.data(),bytes.size());reader.endFile();
    }
    reader.endStream();
    unsigned count[4]={},passes=0,repeats=0;
    for(const auto& s:reader.sessions()) {
        ++count[static_cast<int>(s.verdict)];passes+=s.passes;repeats+=s.repeats;
        std::printf("window %lu: %s, %u records, %u passes, %u repeated",static_cast<unsigned long>(s.id),JournalReader::word(s.verdict),s.records,s.passes,s.repeats);
        if(!s.reason.empty())std::printf(" (%s, wanted record %u)",s.reason.c_str(),s.at);
        std::printf("\n");
    }
    std::printf("files %d, windows %u: %u sealed, %u unsealed, %u torn, %u rejected; %u passes, %u repeats, %u stray records, %u cut tails, %u cut heads\n",
                argc-1,static_cast<unsigned>(reader.sessions().size()),count[0],count[1],count[2],count[3],passes,repeats,reader.orphans(),reader.cutTails(),reader.cutHeads());
    return count[2] || count[3]?1:0;
}
