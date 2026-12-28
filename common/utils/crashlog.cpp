#include "crashlog.h"
#include "commandline.h"
#include "gamelog.h"

#include <Tempest/Except>
#include <Tempest/Platform>

#include <algorithm>
#include <iostream>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <fstream>
#include <cstring>

#if defined(__ANDROID__)
#include <cstdint>
#include <dlfcn.h>  // dladdr
#include <unwind.h> // _Unwind_Backtrace
#endif

#if defined(__cpp_lib_stacktrace)
#include <stacktrace>
#endif

#if (defined(__LINUX__) && !defined(__ANDROID__)) || defined(__APPLE__)
#include <execinfo.h> // backtrace
#include <dlfcn.h>    // dladdr
#include <cxxabi.h>   // __cxa_demangle
#endif

#if defined(__WINDOWS__)
#include <dbg/frames.hpp>
#include <dbg/symbols.hpp>
#endif

static char gpuName[64]="?";

#ifdef __WINDOWS__
#include <windows.h>
#include <dbghelp.h>

/// crash.dmp next to crash.log: the threads, their stacks and the memory that the stacks point to (open it in Visual Studio
/// or WinDbg with the .pdb of the build); the text log of the crash alone has no registers and no other threads
static void writeMiniDump(PEXCEPTION_POINTERS ex) {
  HANDLE file = CreateFileW(L"crash.dmp",GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(file==INVALID_HANDLE_VALUE)
    return;
  MINIDUMP_EXCEPTION_INFORMATION info = {};
  info.ThreadId          = GetCurrentThreadId();
  info.ExceptionPointers = ex;
  info.ClientPointers    = FALSE;
  const auto type = MINIDUMP_TYPE(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
  MiniDumpWriteDump(GetCurrentProcess(),GetCurrentProcessId(),file,type,ex!=nullptr ? &info : nullptr,nullptr,nullptr);
  CloseHandle(file);
  }

#if defined(_MSC_VER) && defined(_WIN64)
/// The text of an exception of C++ that nobody caught (code 0xE06D7363): the filter runs before std::terminate, so terminateHandler does
/// not see it. The record has the object and the list of its types, as the runtime of Visual C++ writes them (ehdata.h).
static void describeCppException(const EXCEPTION_RECORD& r, char* out, size_t size) {
  struct ThrowInfo  { uint32_t attributes; int32_t unwind, compat, types; };
  struct TypeOf     { uint32_t properties; int32_t type, mdisp, pdisp, vdisp; };
  struct Descriptor { const void* vtbl; void* spare; char name[1]; };

  if(r.NumberParameters<4 || r.ExceptionInformation[1]==0 || r.ExceptionInformation[2]==0)
    return;
  const auto  base  = reinterpret_cast<const char*>(r.ExceptionInformation[3]);
  const auto& info  = *reinterpret_cast<const ThrowInfo*>(r.ExceptionInformation[2]);
  const auto  types = reinterpret_cast<const int32_t*>(base+info.types);
  for(int32_t i=0; i<types[0]; ++i) {
    const auto& t    = *reinterpret_cast<const TypeOf*>(base+types[i+1]);
    const auto& name = reinterpret_cast<const Descriptor*>(base+t.type)->name;
    if(i==0)
      std::snprintf(out,size,", C++ %s",name);
    if(std::strcmp(name,".?AVexception@std@@")==0 && t.pdisp<0) {
      auto* e = reinterpret_cast<const std::exception*>(r.ExceptionInformation[1]+uintptr_t(t.mdisp));
      std::snprintf(out+std::strlen(out),size-std::strlen(out),": %s",e->what());
      }
    }
  }
#endif

static LONG WINAPI exceptionHandler(PEXCEPTION_POINTERS ex) {
  SetUnhandledExceptionFilter(nullptr);
  // the code and the place of the fault are the first line of crash.log (0xC0000005 access violation, 0xC00000FD stack overflow)
  char sig[512] = "ExceptionFilter";
  if(ex!=nullptr && ex->ExceptionRecord!=nullptr) {
    auto& r = *ex->ExceptionRecord;
    std::snprintf(sig,sizeof(sig),"ExceptionFilter 0x%08lX at %p",static_cast<unsigned long>(r.ExceptionCode),r.ExceptionAddress);
    if(r.ExceptionCode==EXCEPTION_ACCESS_VIOLATION && r.NumberParameters>=2)
      std::snprintf(sig+std::strlen(sig),sizeof(sig)-std::strlen(sig),", %s 0x%llx",
                    r.ExceptionInformation[0]==0 ? "read" : r.ExceptionInformation[0]==1 ? "write" : "execute",
                    static_cast<unsigned long long>(r.ExceptionInformation[1]));
#if defined(_MSC_VER) && defined(_WIN64)
    if(r.ExceptionCode==0xE06D7363)
      describeCppException(r,sig+std::strlen(sig),sizeof(sig)-std::strlen(sig));
#endif
    }
  writeMiniDump(ex);
  CrashLog::dumpStack(sig, nullptr);
  return EXCEPTION_EXECUTE_HANDLER;
  }

/// the deaths that the C runtime ends with a fast fail, without the filter above: a pure virtual call and a bad parameter of a function of the CRT
static void crtDeath(const char* what) {
  writeMiniDump(nullptr);
  CrashLog::dumpStack(what, nullptr);
  TerminateProcess(GetCurrentProcess(),3);
  }
#endif

#if defined(__ANDROID__)
// what the kernel says about the fault: the code tells a bad address (SEGV_MAPERR 1, SEGV_ACCERR 2) from a tag mismatch of the
// memory tagging of the phone (SEGV_MTEAERR 8, SEGV_MTESERR 9), which names a bug in the heap and not in the place of the crash
static volatile int       faultCode = 0;
static volatile uintptr_t faultAddr = 0;

// alternate stack for the signal handler so it can run even when the main stack is exhausted
static stack_t sigStack = {};
static bool    sigStackReady = false;

static void writeFault(std::ostream& out) {
  if(faultCode==0)
    return;
  out << "fault: si_code=" << int(faultCode) << " si_addr=0x" << std::hex << uintptr_t(faultAddr) << std::dec << std::endl;
  }

static void setupSigStack() {
  if(sigStackReady)
    return;
  constexpr size_t sz = 64 * 1024; // 64 KiB should be enough for the trace and file write
  void* mem = std::malloc(sz);
  if(mem==nullptr)
    return;
  sigStack.ss_sp    = mem;
  sigStack.ss_size  = sz;
  sigStack.ss_flags = 0;
  if(sigaltstack(&sigStack, nullptr)!=0) {
    std::free(mem);
    return;
    }
  sigStackReady = true;
  }
#endif

static void signalHandler(int sig) {
  const char* sname = nullptr;
  char buf[16]={};
  if(sig==SIGSEGV)
    sname = "SIGSEGV";
  else if(sig==SIGABRT)
    sname = "SIGABRT";
  else if(sig==SIGFPE)
    sname = "SIGFPE";
  else if(sig==SIGABRT)
    sname = "SIGABRT";
  else {
    std::snprintf(buf,16,"%d",sig);
    sname = buf;
    }

  CrashLog::dumpStack(sname, nullptr);
  // do not re-raise: the alternate stack and non-resetting handler let dumpStack finish;
  // terminate the process directly to avoid a second signal with a reset handler
  _exit(128 + sig);
  }

[[noreturn]]
static void terminateHandler() {
  char msg[128] = "std::terminate";
  std::exception_ptr p = std::current_exception();
  std::string extGpuLog;
  if(p) {
    try {
      std::rethrow_exception(p);
      }
    catch (GothicNotFoundException& ) {
      std::signal(SIGABRT, SIG_DFL); // avoid recursion
      std::abort();
      }
    catch (Tempest::DeviceLostException& e) {
      std::snprintf(msg,sizeof(msg),"DeviceLostException(%s)",e.what());
      extGpuLog = e.log();
      }
    catch (Tempest::BadTextureCastException& e) {
      std::snprintf(msg,sizeof(msg),"BadTextureCastException(%s)",e.what());
      }
    catch (std::system_error& e) {
      std::snprintf(msg,sizeof(msg),"std::system_error(%s)",e.what());
      }
    catch (std::runtime_error& e) {
      std::snprintf(msg,sizeof(msg),"std::runtime_error(%s)",e.what());
      }
    catch (std::logic_error& e) {
      std::snprintf(msg,sizeof(msg),"std::logic_error(%s)",e.what());
      }
    catch (std::bad_alloc& e) {
      std::snprintf(msg,sizeof(msg),"std::bad_alloc(%s)",e.what());
      }
    catch (std::exception& e) {
      std::snprintf(msg,sizeof(msg),"std::exception(%s)",e.what());
      }
    catch (...) {
      }
    }
  CrashLog::dumpStack(msg, extGpuLog.c_str());
  std::signal(SIGABRT, SIG_DFL); // avoid recursion
  std::abort();
  }

void CrashLog::setup() {
#ifdef __WINDOWS__
  SetUnhandledExceptionFilter(exceptionHandler);
  // the handler of a stack overflow needs some stack of its own (the trace and the dump)
  ULONG guarantee = 128*1024;
  SetThreadStackGuarantee(&guarantee);
#if defined(_MSC_VER)
  _set_purecall_handler([]() { crtDeath("pure virtual function call"); });
  _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
    crtDeath("invalid parameter of a function of the C runtime");
    });
#endif
#endif

#if defined(__ANDROID__)
  {
    setupSigStack();
    struct sigaction sa = {};
    sa.sa_sigaction = [](int sig, siginfo_t* info, void*) {
      if(info!=nullptr) {
        faultCode = info->si_code;
        faultAddr = uintptr_t(info->si_addr);
        }
      signalHandler(sig);
      };
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = int(SA_SIGINFO | SA_ONSTACK); // use alternate stack, do NOT reset handler
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS,  &sa, nullptr);
  }
#else
  std::signal(SIGSEGV, &signalHandler);
#endif
  std::signal(SIGABRT, &signalHandler);
  std::signal(SIGFPE,  &signalHandler);
  std::signal(SIGABRT, &signalHandler);
  std::set_terminate(terminateHandler);
  }

void CrashLog::setGpu(std::string_view name) {
  if(name.empty())
    return;
  std::strncpy(gpuName,name.data(),sizeof(gpuName)-1);
  }

static void (*logFlush)() = nullptr;

void CrashLog::setLogFlush(void (*fn)()) {
  logFlush = fn;
  }

void CrashLog::dumpStack(const char *sig, const char *extGpuLog) {
#if !defined(__cpp_lib_stacktrace) && defined(__WINDOWS__)
  dbg::symdb          db;
  dbg::call_stack<64> traceback;
#endif
  if(sig==nullptr)
    sig = "SIGSEGV";
  if(logFlush!=nullptr)
    logFlush();   // log.txt as far as it goes, before anything else can fail

  std::cout.setf(std::ios::unitbuf);
  std::cout << std::endl << "---crashlog(" <<  sig   << ")---" << std::endl;
  writeSysInfo(std::cout);
  tracebackGpu(std::cout, extGpuLog);
#if defined(__cpp_lib_stacktrace)
  tracebackStd(std::cout);
#elif defined(__WINDOWS__)
  traceback.collect(0);
  traceback.log(db, std::cout);
#elif defined(__ANDROID__)
  tracebackAndroid(std::cout);
#elif defined(__LINUX__) || defined(__APPLE__)
  tracebackLinux(std::cout);
#endif
  std::cout << std::endl;

  std::ofstream fout("crash.log");
  fout.setf(std::ios::unitbuf);
  fout << "---crashlog(" <<  sig << ")---" << std::endl;
#if defined(__ANDROID__)
  writeFault(fout);
#endif
  writeSysInfo(fout);
  tracebackGpu(fout, extGpuLog);
#if defined(__cpp_lib_stacktrace)
  tracebackStd(fout);
#elif defined(__WINDOWS__)
  traceback.log(db, fout);
#elif defined(__ANDROID__)
  tracebackAndroid(fout);
#elif defined(__LINUX__) || defined(__APPLE__)
  tracebackLinux(fout);
#endif
  fout << std::endl << "---the last lines of the log---" << std::endl;
  GameLog::writeTail(fout,80);
  fout.flush();
  }

void CrashLog::tracebackStd(std::ostream &out) {
#if defined(__cpp_lib_stacktrace)
  auto trace = std::stacktrace::current();

  uint32_t frameId = 0;
  for (auto& i : trace) {
    out << " #" << frameId  << "\t" << i.description() << ":" << i.source_line() << " in " << i.source_file() << std::endl;
    ++frameId;
    }
#endif
  }

void CrashLog::tracebackAndroid(std::ostream &out) {
#if defined(__ANDROID__)
  struct Backtrace {
    void*  frames[64] = {};
    size_t count = 0;
    } trace;
  _Unwind_Backtrace([](_Unwind_Context* context, void* arg) {
    auto& trace = *static_cast<Backtrace*>(arg);
    const uintptr_t pc = _Unwind_GetIP(context);
    if(pc!=0)
      trace.frames[trace.count++] = reinterpret_cast<void*>(pc);
    return trace.count==64 ? _URC_END_OF_STACK : _URC_NO_REASON;
    }, &trace);

  for(size_t i=0; i<trace.count; ++i) {
    Dl_info info = {};
    out << "#" << i+1 << ": ";
    if(dladdr(trace.frames[i], &info)) {
      const uintptr_t offset = reinterpret_cast<uintptr_t>(trace.frames[i])-reinterpret_cast<uintptr_t>(info.dli_fbase);
      out << (info.dli_sname ? info.dli_sname : "?") << " - " << (info.dli_fname ? info.dli_fname : "?");
      out << " + 0x" << std::hex << offset << std::dec;
      }
    else {
      out << trace.frames[i];
      }
    out << std::endl;
    }
#endif
  }

void CrashLog::tracebackLinux(std::ostream &out) {
#if (defined(__LINUX__) && !defined(__ANDROID__)) || defined(__APPLE__)
  // inspired by https://gist.github.com/fmela/591333/36faca4c2f68f7483cd0d3a357e8a8dd5f807edf (BSD)
  void *callstack[64] = {};
  char **symbols = nullptr;
  int framesNum = 0;
  framesNum = backtrace(callstack, 64);
  symbols = backtrace_symbols(callstack, framesNum);
  if(symbols != nullptr) {
    int skip = 4; // skip the signal handler frames
    bool loop = true;
    Dl_info info;
    const char* frame = "";
    for(int i = skip; i < framesNum && loop; i++) {
      if(dladdr(callstack[i], &info) && info.dli_sname) {
        int status = -1;
        if(info.dli_sname[0] == '_')
          frame = abi::__cxa_demangle(info.dli_sname, NULL, 0, &status);
        frame = status == 0 ? frame : info.dli_sname == 0 ? symbols[i] : info.dli_sname;
        }
      if(!strcmp("main", frame)) {
        // looping beyond the main() causes crashes
        loop = false;
        }
      if(strcmp(frame, symbols[i]))
        out << "#" << i-skip+1 << ": " << frame << " - " << symbols[i] << std::endl;
      else
        out << "#" << i-skip+1 << ": " << frame << std::endl;
      }
    free(symbols);
    }
#endif
  }

void CrashLog::tracebackGpu(std::ostream& out, const char* extGpuLog) {
  if(extGpuLog==nullptr || extGpuLog[0]=='\0')
    return;
  out << std::endl;
  out << "---gpulog begin---" << std::endl;
  out << extGpuLog << std::endl;
  out << "---gpulog end  ---" << std::endl;
  out << std::endl;
  }

void CrashLog::writeSysInfo(std::ostream &fout) {
  fout << "GPU: " << gpuName << std::endl;
  const std::string mem = memoryInfo();
  if(!mem.empty())
    fout << "memory: " << mem << std::endl;
  const std::string maps = mappingsSummary(12);
  if(!maps.empty())
    fout << maps << std::endl;
  }

std::string CrashLog::memoryInfo() {
  std::string ret;
#if defined(__ANDROID__) || defined(__linux__)
  auto grab = [&ret](const char* path, std::initializer_list<const char*> keys) {
    std::ifstream f(path);
    std::string   line;
    while(std::getline(f,line)) {
      for(auto k:keys) {
        if(line.compare(0,std::strlen(k),k)!=0)
          continue;
        for(auto& c:line)
          if(c=='\t')
            c = ' ';
        ret += line;
        ret += "; ";
        }
      }
    };
  grab("/proc/self/status",{"VmSize","VmRSS","VmHWM","VmSwap","Threads"});
  grab("/proc/meminfo",    {"MemTotal","MemAvailable","SwapTotal","SwapFree"});
  {
    std::ifstream f("/proc/sys/vm/max_map_count");
    std::string   v;
    if(f>>v)
      ret += "max_map_count: "+v+"; ";
  }
  {
    // every file that is mapped (the archives of the game, the libraries, the memory of the GPU) takes some of the limit
    std::ifstream f("/proc/self/maps");
    std::string   line;
    size_t        count = 0;
    while(std::getline(f,line))
      ++count;
    ret += "maps: "+std::to_string(count)+"; ";
  }
#endif
  return ret;
  }

#if defined(__ANDROID__) || defined(__linux__)
namespace {
struct MapGroup {
  char     key[96];
  uint64_t bytes;
  uint32_t count;
  };

// reads the file of the mappings into the groups of the same file (name) and rights, returns the size of all mappings
uint64_t groupMappings(const char* path, MapGroup* groups, size_t maxGroups, size_t& numGroups) {
  static char buf[4096];
  numGroups = 0;

  std::FILE* f = std::fopen(path,"r");
  if(f==nullptr)
    return 0;
  std::setvbuf(f,buf,_IOFBF,sizeof(buf));

  uint64_t total = 0;
  char     line[640];
  while(std::fgets(line,sizeof(line),f)!=nullptr) {
    unsigned long long a = 0, b = 0;
    char               perms[8] = {};
    int                pos = 0;
    if(std::sscanf(line,"%llx-%llx %7s %*s %*s %*s %n",&a,&b,perms,&pos)<3 || b<a)
      continue;

    // the name starts after the inode: empty for the anonymous memory
    const char* name = line+pos;
    size_t      len  = std::strlen(name);
    while(len>0 && (name[len-1]=='\n' || name[len-1]=='\r' || name[len-1]==' '))
      --len;
    if(len==0) {
      name = "[anon]";
      len  = std::strlen(name);
      } else if(len>56) {
      name += len-56;   // the end of a long path is the file
      len   = 56;
      }

    char key[96];
    std::snprintf(key,sizeof(key),"%.*s %s",int(len),name,perms);

    const uint64_t size = uint64_t(b-a);
    total += size;

    MapGroup* g = nullptr;
    for(size_t i=0; i<numGroups; ++i)
      if(std::strcmp(groups[i].key,key)==0) {
        g = &groups[i];
        break;
        }
    if(g==nullptr) {
      if(numGroups<maxGroups) {
        g = &groups[numGroups++];
        } else {
        g = &groups[maxGroups-1];   // the last group takes everything that does not fit
        std::snprintf(g->key,sizeof(g->key),"(other)");
        }
      if(g->count==0 && g->bytes==0)
        std::snprintf(g->key,sizeof(g->key),"%s",key);
      }
    g->bytes += size;
    g->count += 1;
    }
  std::fclose(f);
  return total;
  }
}
#endif

std::string CrashLog::mappingsSummary(size_t top, double minTotalGb) {
#if defined(__ANDROID__) || defined(__linux__)
  constexpr size_t maxGroups = 96;
  static MapGroup  groups[maxGroups];
  std::memset(groups,0,sizeof(groups));

  size_t         num   = 0;
  const uint64_t total = groupMappings("/proc/self/maps",groups,maxGroups,num);
  const double   gb    = double(total)/(1024.0*1024.0*1024.0);
  if(num==0 || gb<minTotalGb)
    return std::string();

  std::sort(groups,groups+num,[](const MapGroup& l, const MapGroup& r){ return l.bytes>r.bytes; });

  try {
    char head[96];
    std::snprintf(head,sizeof(head),"mappings: %.1f GB in %zu groups: ",gb,num);
    std::string ret = head;
    for(size_t i=0; i<num && i<top; ++i) {
      char item[160];
      std::snprintf(item,sizeof(item),"%s%s %.2f GB x%u",i==0 ? "" : " | ",groups[i].key,
                    double(groups[i].bytes)/(1024.0*1024.0*1024.0),unsigned(groups[i].count));
      ret += item;
      }
    return ret;
    }
  catch(...) {
    // no memory even for the text
    return std::string();
    }
#else
  (void)top;
  (void)minTotalGb;
  return std::string();
#endif
  }