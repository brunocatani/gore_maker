#include "Crash.h"
#include <Windows.h>
#include <DbgHelp.h>
#include <cstdio>

// SCISSORS code that reads the engine through one of the lab's stand-in
// objects faults. This names where, so that read can be moved behind a seam.
namespace gore {
    namespace {
        LONG WINAPI report(EXCEPTION_POINTERS* info) {
            const HANDLE process=GetCurrentProcess(),thread=GetCurrentThread();
            std::fprintf(stderr,"gore_maker: fault %08lX; SCISSORS code reached the engine here:\n",info->ExceptionRecord->ExceptionCode);
            SymSetOptions(SYMOPT_UNDNAME|SYMOPT_DEFERRED_LOADS|SYMOPT_LOAD_LINES);
            SymInitialize(process,nullptr,TRUE);
            CONTEXT context=*info->ContextRecord;
            STACKFRAME64 frame{};
            frame.AddrPC.Offset=context.Rip;frame.AddrPC.Mode=AddrModeFlat;
            frame.AddrFrame.Offset=context.Rbp;frame.AddrFrame.Mode=AddrModeFlat;
            frame.AddrStack.Offset=context.Rsp;frame.AddrStack.Mode=AddrModeFlat;
            for(int depth=0;depth<24&&StackWalk64(IMAGE_FILE_MACHINE_AMD64,process,thread,&frame,&context,nullptr,SymFunctionTableAccess64,SymGetModuleBase64,nullptr);++depth) {
                char buffer[sizeof(SYMBOL_INFO)+512]{};
                auto* symbol=reinterpret_cast<SYMBOL_INFO*>(buffer);
                symbol->SizeOfStruct=sizeof(SYMBOL_INFO);symbol->MaxNameLen=511;
                DWORD64 offset{};IMAGEHLP_LINE64 line{};line.SizeOfStruct=sizeof(line);DWORD column{};
                const bool named=SymFromAddr(process,frame.AddrPC.Offset,&offset,symbol)!=FALSE;
                const bool placed=SymGetLineFromAddr64(process,frame.AddrPC.Offset,&column,&line)!=FALSE;
                std::fprintf(stderr,"  %s",named?symbol->Name:"?");
                if(placed)std::fprintf(stderr,"  (%s:%lu)",line.FileName,line.LineNumber);
                std::fputc('\n',stderr);
            }
            std::fflush(stderr);
            return EXCEPTION_EXECUTE_HANDLER;
        }
    }
    void reportCrashes() {SetUnhandledExceptionFilter(report);}
}
