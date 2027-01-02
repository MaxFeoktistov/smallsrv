/*
 * Copyright (C) 1999-2026 Maksim Feoktistov.
 *
 * This file is part of Small HTTP server project.
 * Author: Maksim Feoktistov
 *
 *
 * Small HTTP server is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License.
 *
 * Small HTTP server is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see https://www.gnu.org/licenses/
 *
 * Contact addresses for Email:  support@smallsrv.com
 *
 *
 */

#ifdef TLSVPN
#include "vpn.h"
#endif

#if defined(SYSUNIX) && ! defined(AT_ARM)
#ifdef __has_include
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define  USE_GLIBC_BACKTRACE  1
#else
#warning "No execinfo.h"
#endif // __has_include(<execinfo.h>)
#else
#warning "__has_include undefined"
#if defined(__GLIBC__) && !defined(__UCLIBC__)
#include <execinfo.h>
#define  USE_GLIBC_BACKTRACE  1
#endif // __GLIBC__
#endif // __has_include
#endif // SYSUNIX

#ifndef USE_GLIBC_BACKTRACE
#define ucontext_t void
#endif

extern char __executable_start[];

extern "C" void dbg_backtrace()
{
#ifdef USE_GLIBC_BACKTRACE
    void *btr[16];
    char str[512];
    char *pstr = str;
    int  n;

    n = backtrace(btr, 16);
    for(int i = 1; i < n; i++)
    {
      if( btr[i] >  __executable_start && btr[i] < &_end)
        pstr += sprintf(pstr, " %lX", (long) ((char *) (btr[i]) - __executable_start));
    }

    debug("Call trace: %s", str);
#endif
}

timeval  TVal;
void  SignalHandler(int)
{
  if(is_no_exit)
  { is_no_exit = 0;
    debug("\nBye...\n");
    /*

     if(unsave_limit>1)
     {unsave_limit=1;
      RelProt();
     }

     */
  }
};

void  SignalUSR(int)
{
//RelProt();
  UDoneSepLog();
  signal(SIGUSR1, SignalUSR);
}

#ifdef SEPLOG
void  SignalUSR2(int)
{
  if(shm)
  {
    shm->reply = REPLY_INPROGRESS;
    switch(shm->cmd) {
      case CMD_EXIT:
        is_no_exit = 0;
        break;
      case CMD_SAVELOG:
        SaveAllLog();
        shm->reply = REPLY_DONE;
        break;
      case CMD_START_VPNCL:
#ifdef TLSVPN
        if ((!(s_aflg & AFL_VPNCLN)) && vpn_remote_host && vpn_remote_host[0]) {
          CreateThread(&secat, (0x5000 + sizeof(VPNclient) + MAX_MTU + 0xFFF) & ~0xFFF, VPNClient, (void *)0, 0, &trd_id);
        }
        is_no_exit = RUN_SERVERS | RUN_VPNCL;
#endif
        shm->reply = REPLY_DONE;
        break;
      case CMD_STOP_VPNCL :
        is_no_exit = RUN_SERVERS;
        shm->reply = REPLY_DONE;
        break;
      case CMD_SEND_MAIL  :
        SMTPCounter = 0x7FF;
        shm->reply = REPLY_DONE;
        break;
      case  CMD_LOAD_DOMENS:
        LoadDomainM();
        break;
      default:
        shm->reply = REPLY_UNKNOWN_CMD;
    }
    shm->cmd = 0;
#ifdef USE_FUTEX
    futex((int *)&shm->reply, FUTEX_WAKE, 1, 0, 0, 0);
#endif

  }
  signal(SIGUSR2, SignalUSR2);
}

#endif

void signalHUP(int )
{
  if(is_no_exit)
  {
    // Toggle VPN client connection (Connect/Disconnect)
    is_no_exit = 2 | (is_no_exit ^ 1);
    signal(SIGHUP, signalHUP);
  }
}

#include <sys/resource.h>

typedef void (*tsighandler)(int, siginfo_t*, void*);

//void  ErrHandler(int)
int pid_to_wait;
void signalChild(int, siginfo_t* info, ucontext_t* ptr)
{
  int status;
  if( /*info->si_code==CLD_EXITED && */ info->si_pid > 0 )
  {
    waitpid(info->si_pid, (int *)&status, WNOHANG);
    //pid_to_wait=info->si_pid;
    SendEvent(pid_to_wait, info->si_pid);
  }


}
extern "C" ulong _etext, _edata;
#ifdef FIX_EXCEPT
jmp_buf  jmp_env;

#endif
int ext_cntr, ext_cntr2, ext_cntr3, ext_cnt4;
time_t last_ext_time;

#if  (!defined(NOTINTEL)) || defined(x86_64)
void DebugStack(u_long *esp1)
{
  u_long *esp = esp1;
  union {
    u_long *mesp;
    u_long mlesp;
  };
  if(ext_cntr) return;
  ext_cntr++;
  int i = 0;
  u_long rez[6];
  u_long min;
// mesp=esp+128;
// mlesp=(((ulong)esp)+0xFFF) & ~0xFFF;
  mlesp = (((u_long)esp) | 0xFFF) ;
// if(mlesp>max  )mlesp=max;
  min = (u_long) DebugStack;
  min &= ~0xFFFFF;
  rez[0] = min;
  rez[1] = (u_long)&_edata;
  rez[2] = (u_long)&_etext;
  rez[3] = 0;
  rez[4] = 0;

  if( esp < (u_long *) &_edata )
  {
    debug("Invalid stask range %X-%X", esp, mesp);
    return;
  }

  while(esp < mesp)
  {
    if(*esp > min && *esp < (u_long)&_etext)
    {
      rez[i] = *esp;
      i++;
      if(i >= 5)break;
    }
    esp++;
  }
#ifdef x86_64
  debug("In stack (%lX-%lX) found %u return address: %lX %lX %lX %lX %lX start: %lX\n",
        esp1, mesp, i, rez[0], rez[1], rez[2], rez[3], rez[4], __executable_start);
#else
  debug("In stack (%X-%X) found %u return address: %X %X %X %X %X\n", esp1, mesp, i, rez[0], rez[1], rez[2], rez[3], rez[4]);
#endif

  ext_cntr--;


};
#endif

void signalSegv(int, siginfo_t* info, ucontext_t* ptr)
{
  int i;
  int ll;
  Req *r;
  time_t  tt;

  if(!ext_cntr3) {
    ext_cntr3++;
    tt = time(0);
    if( tt < last_ext_time)
    {
      if(ext_cnt4 > 3) goto lbRestart;
    }
    else ext_cnt4 = 0;
    last_ext_time = tt + 20;
    ext_cnt4++;

#ifdef FIX_EXCEPT

    unsave_limit = 1;
    ll = GetCurrentThreadId();
#ifdef x86_64
    debug("\r\nException at %lX (%lX) pid=%d code: %X thread %d stack:\r\n", (long)info->si_addr, ptr ? ptr->uc_mcontext.gregs[REG_RIP] : 0l, info->si_pid, info->si_code, ll);
#elif  (!defined(NOTINTEL))
    debug("\r\nException at %X (%X) pid=%d code: %X thread %d stack:\r\n", info->si_addr, ptr ? ptr->uc_mcontext.gregs[REG_EIP] : 0, info->si_pid, info->si_code, ll);
#else
    debug("\r\nException at %X pid=%d code: %X thread %d stack:\r\n", info->si_addr, info->si_pid, info->si_code, ll);

#endif

    dbg_backtrace();

// debug("\nExeption at %X\n last back in stack: %X %X\n",info->si_addr,i,ll);


    unsave_limit = 0x3F00;
    for(i = 0; i < max_tsk; ++i)if( ((u_long)(r = rreq[i])) > 1  && r->thread_id == ll )
      {
        debug("Found error thread %u %.96s", i, r->inf );
#if  defined(x86_64)
        if(ptr && ptr->uc_mcontext.gregs[REG_RSP])
        {
          DebugStack((u_long *) (ptr->uc_mcontext.gregs[REG_RSP]));
          debug("regs: "
          "RDI=%lX "
          "RSI=%lX "
          "RBP=%lX "
          "RBX=%lX "
          "RDX=%lX "
          "RAX=%lX "
          "RCX=%lX "
          "R8=%lX "
          "R9=%lX "
          "R10=%lX "
          "R11=%lX "
          "R12=%lX "
          "R13=%lX "
          "R14=%lX "
          "R15=%lX\r\n"          ,
          ptr->uc_mcontext.gregs[REG_RDI],
          ptr->uc_mcontext.gregs[REG_RSI],
          ptr->uc_mcontext.gregs[REG_RBP],
          ptr->uc_mcontext.gregs[REG_RBX],
          ptr->uc_mcontext.gregs[REG_RDX],
          ptr->uc_mcontext.gregs[REG_RAX],
          ptr->uc_mcontext.gregs[REG_RCX],
          ptr->uc_mcontext.gregs[REG_R8],
          ptr->uc_mcontext.gregs[REG_R9],
          ptr->uc_mcontext.gregs[REG_R10],
          ptr->uc_mcontext.gregs[REG_R11],
          ptr->uc_mcontext.gregs[REG_R12],
          ptr->uc_mcontext.gregs[REG_R13],
          ptr->uc_mcontext.gregs[REG_R14],
          ptr->uc_mcontext.gregs[REG_R15] );
        }
#elif !defined(NOTINTEL)
        if(ptr && ptr->uc_mcontext.gregs[REG_ESP]) {
          DebugStack((u_long *) (ptr->uc_mcontext.gregs[REG_ESP]));
          debug("regs: "
          "EDI=%X "
          "ESI=%X "
          "EBP=%X "
          "EBX=%X "
          "EDX=%X "
          "EAX=%X "
          "ECX=%X \r\n",
          ptr->uc_mcontext.gregs[REG_EDI],
          ptr->uc_mcontext.gregs[REG_ESI],
          ptr->uc_mcontext.gregs[REG_EBP],
          ptr->uc_mcontext.gregs[REG_EBX],
          ptr->uc_mcontext.gregs[REG_EDX],
          ptr->uc_mcontext.gregs[REG_EAX],
          ptr->uc_mcontext.gregs[REG_ECX]
          );
        }

//   asm volatile("movl %%ebp, %%eax \n":"=&a" (ll) )  ;
//   DebugStack((ulong *) ll);

#endif

        ext_cntr3--;
        longjmp(r->jmp_env, 1);
        return ;
      }


    debug("Not found error thread %X", ll);

#endif


  }

lbRestart:
  if(is_no_exit)
  {
    is_no_exit = 0;
    s_aflg |= AFL_EXIT;
    StopSocket();
    unsave_limit = 1;
#ifndef ARM

#if 0

    void **bp, *ip;
    debug("\nPlease send this part of log to support@smallsrv.com: " STRVER " Exception at %X  EIP=%X\n"
          "EAX=%X EBX=%X ECX=%X EDX=%X ESI=%X EDI=%X ESP=%X; stack trace:\n"
          , info->si_addr, ptr->uc_mcontext.gregs[REG_EIP]
          , ptr->uc_mcontext.gregs[REG_EAX]
          , ptr->uc_mcontext.gregs[REG_EBX]
          , ptr->uc_mcontext.gregs[REG_ECX]
          , ptr->uc_mcontext.gregs[REG_EDX]
          , ptr->uc_mcontext.gregs[REG_ESI]
          , ptr->uc_mcontext.gregs[REG_EDI]
          , ptr->uc_mcontext.gregs[REG_ESP]
         );
    bp = (void**)ptr->uc_mcontext.gregs[REG_EBP];
    do {
      ip = bp[1];
      if(!ip)break;
//   debug("%X->%X ",ip, ((ulong*) ip)[-1] );
      debug("%X ", ip );
      if(bp >= (void**)bp[0] ) break;
      bp = (void**)bp[0];
    } while( bp );
#endif
    /*

     if(unsave_limit>1)
     {unsave_limit=1;
      RelProt();
     }

     */
#endif

//  CloseServer();
#if defined(x86_64)
    if( (!ext_cntr2) && ptr && ptr->uc_mcontext.gregs[REG_RSP]) {ext_cntr2++; DebugStack((u_long *) (ptr->uc_mcontext.gregs[REG_RSP])); ext_cntr2 = 0; }
#elif  !defined(NOTINTEL)
    if( (!ext_cntr2) && ptr && ptr->uc_mcontext.gregs[REG_ESP]) {ext_cntr2++; DebugStack((u_long *) (ptr->uc_mcontext.gregs[REG_ESP])); ext_cntr2 = 0; }
#endif
  }
  longjmp(jmp_env, 1);
  //execve(cmdline,,)
//   if( !vfork() )
//     execl(__argv[0],__argv[0],0);
//   exit(0);
};


int last[8] = {-1, -1, -1, -1, -1, -1};
struct rlimit  rlim = {0x7FFFFFF, 0x7FFFFFF};

#if defined(_BSD_VA_LIST_) || defined(NOTINTEL)
int main
#else
extern "C"
int main
#endif
(int argc, char *argv[] )
{ int ll;
  union {
    fd_set set;
    struct stat stt;
    int tmp[2];
  };
  fd_set er_set;
  int s, i, j, k, kk;
  char *t, *p;

  __argv = argv;
#ifdef SEPLOG
  gLog.Init(0);//"");
//PreInitSepLog(&gLog);
  sepLog[0] = &gLog;
#endif

#ifdef FIX_EXCEPT


  if(setjmp(jmp_env))
  {
    char *prc =__argv[0];
    char bfr[128];

    if(*prc != '/')
    {
      if(readlink("/proc/self/exe", bfr, 128) > 0)
        prc = bfr;
    }
    sleep(3);
    if( !vfork() )
      execl(prc, prc, 0);
    exit(0);
  }

#endif
  cmdline = argv[0];
  if(argc > 1 )
  {
    /*
    if( DWORD_PTR(argv[1][0]) == 0x00762D2D x4CHAR("--v") || DWORD_PTR(argv[1][0]) == 0x65762D2D x4CHAR("--ve") )
    {
      printf("%s\n", sSMALL_HTT);
      exit(0);
    }
    if( DWORD_PTR(argv[1][0]) ==  0x003F2D2D x4CHAR("--?")   ||
        DWORD_PTR(argv[1][0]) ==  0x00682D2D x4CHAR("--h")   ||
        DWORD_PTR(argv[1][0]) == 0x65682D2D x4CHAR("--he") )
    {
      PrintHelp();

      exit(0);
    }
    */
    i = DWORD_PTR(argv[1][0]);
    if(! (i & 0xFF0000) ) i &= 0xFFFF;
    switch(i)
    {
      case 0x00762D x4CHAR("-v") :
      case 0x00762D2D x4CHAR("--v") :
      case 0x65762D2D x4CHAR("--ve") :
        printf("%s\n", sSMALL_HTT);
        exit(0);
      case  0x003F2D x4CHAR("-?"):
      case  0x003F2D2D x4CHAR("--?"):
#if defined(CONFIG_CONFIG) && ! defined(CONFIG_CURRENT_DIR)
        if( LoadLangCfg(CONFIG_CONFIG "shs_lang.cfg" ) < 0 )
#endif
          LoadLangCfg( "shs_lang.cfg" );

      case  0x00682D x4CHAR("-h"):
      case  0x00682D2D x4CHAR("--h"):
      case 0x65682D2D x4CHAR("--he"):
        PrintHelp();
        exit(0);
      case 0x00632D2D x4CHAR("--c"):
        if(argc > 2)
        {
          if(!PrepCfg( argv[2] ) )
          {
            if(argv[2][0] != '.' && (t = strrchr(argv[2], '/' )) )
            {
              *t = 0;
              chdir(argv[2]);
              *t = '/';
            }
            goto lbSkipCfg;
          }


        }

    }
  }
  /*
  if(argc>2 && DWORD_PTR(argv[1][0]) == 0x00632D2D x4CHAR("--c") )
  {
    if(!PrepCfg( argv[2] ) )
    {
      if(argv[2][0]!='.' && (t=strrchr(argv[2],'/' )) )
      {
        *t=0;
         chdir(argv[2]);
        *t='/';
      }
    }
  }
  else
    */


#if defined(CONFIG_CONFIG) && ! defined(CONFIG_CURRENT_DIR)
  if(! PrepCfg( CONFIG_CONFIG "httpd.cfg"))
  {
    chdir(CONFIG_CONFIG);
  }
  else
#endif
    if( (p = stristr(t = argv[0], ".ex") ) )
    {
      char *tt;

      ll = p - t + 1;
      if(*t == '"') {
        t++;
        ll--;
      }
      tt = (char *) malloc(ll + 8);
      if(!tt) return 1;
      memcpy(tt, t, ll);
      DWORD_PTR(tt[ll]) = 0x676663 x4CHAR("cfg");
      if(PrepCfg(tt)) {
        free(tt);
        if(PrepCfg("httpd.cfg") )
          if( ! PrepCfg("/etc/shttp/httpd.cfg") )
          {
            chdir("/etc/shttp");
          };
      }
    }
lbSkipCfg:
  InitParam( (char*)argv );
#if defined(CONFIG_CONFIG) && ! defined(CONFIG_CURRENT_DIR)
  if( LoadLangCfg(CONFIG_CONFIG "shs_lang.cfg" ) < 0 )
#endif
    LoadLangCfg("shs_lang.cfg" );

#ifndef CD_VER
#ifndef FREEVER
// CheckCode((uchar *)user_name,chk_code3,0);
  CheckCode((uchar *)user_name, chk_code3a, 0);
#endif
#endif

  if(s_flg & FL_HIDE)
  { // Daimonize
#ifndef LPC_ARM
    if( ( ll = fork() ) )
    { exit(0);
    }
#else
    daemon(1, 1);
#endif
    if( setsid() < 0 )
    {
      printf("Running as daimon\n");
    }
    pipe(tmp);
  }
  puid = getuid();
  ppid = getpid();
  signal(SIGTERM, SignalHandler);
  signal(SIGINT, SignalHandler);
  signal(SIGQUIT, SignalHandler);
  signal(SIGABRT, SignalHandler);
//signal(SIGSEGV,  ErrHandler);
  signal(SIGUSR1, SignalUSR);
#ifdef SEPLOG
  signal(SIGUSR2, SignalUSR2);
#endif
#ifdef USE_PTHREAD_MUTEX
  signal(SIGRTMIN, SignalFreeMutex);
#endif

  signal(SIGHUP, signalHUP);
  signal(SIGPIPE, SIG_IGN);
// signal(SIGCHILD  ,SignalChild);
// SIGCANCEL

  struct sigaction action;
  memset(&action, 0, sizeof(action));
  action.sa_sigaction = (tsighandler) signalSegv;
  action.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &action, NULL);

  action.sa_sigaction = (tsighandler) signalChild;
  sigaction(SIGCHLD, &action, NULL);

  //if()
  {
    if(setrlimit(RLIMIT_CORE,  &rlim))
      debug("Cant set ulimit %d %s\n", errno, strerror(errno) )  ;
  }
// debug("point 0 ...");

  if(s_flg & FL_HIDE) {s_flg |= FL_NOICON;}
  if(flog)
  {
    struct tm *stm;
    if(stat(flog, &stt) < 0)
    {
      if((ll = creat(flog, 0600)) >= 0)
      {
        fstat(ll, &stt);
        _lclose(ll);
      }
    }
    stm = localtime( (time_t *) & (stt.st_ctime));
    if(stm) lastday = stm->tm_mday;
  }
  if( InitApplication() <= 0 )return 0;

  for(i = 0; i < TOTAL_SERVICES; ++i) //if( runed[i]<max_srv[i] )
    for(k = 0; k < MAX_ADAPT; ++k)    if( (j = soc_srv[i + k * MAX_SERV]) > 0)
      {
        maxKeepAliveSet.Set(j);
        //debug("FD Set %d\n",)
        //   printf("\rSET: %d %d %d\n",i,k,j);
      }

//do{sleep(1); }while(is_no_exit || (s_aflg&AFL_RESTART) );
// debug("point 1 ...");
  while(is_no_exit)
  {
    s = 0;
//  FD_ZERO(&set);
    memcpy(&set, &KeepAliveSet, sizeof(set) );
    for(i = 0; i < TOTAL_SERVICES; ++i)
      if( runed[i] >= max_srv[i] && max_srv[i] )
      {
        for(k = 0; k < MAX_ADAPT; ++k)
          if( (j = soc_srv[i + k * MAX_SERV]) > 0) {
            FD_CLR(j, &set);
            // printf("\rCLR: %d %d %d\n",i,k,j);
          }
        if(KeepAliveList && ( (SRV_HTTP_MSK | SRV_PROXY_MSK | SRV_SSL_MSK) & (1 << i) ) && max_srv[i] )
        {
          MyLock(KeepAliveMutex);
          for(kk = 0; kk < KeepAliveCount; kk++)
          {
            if( (KeepAliveList[kk]->flsrv[1] & MAX_SERV_MASK) == k) FD_CLR(KeepAliveList[kk]->s, &set);
          }
          MyUnlock(KeepAliveMutex);
        }
      }
    TVal.tv_sec = 1;
    TVal.tv_usec = 500000;
    memcpy(&er_set, &set, sizeof(er_set));
    if( (j = select(keep_alive_max_fd + 1, &set, 0, &er_set, &TVal)) > 0 )
    {
      //DBGLA("select return %u", j)
      for(i = 0; i < TOTAL_SERVICES; ++i)
      {
        if(runed[i] < max_srv[i] )
          for(k = 0; k < MAX_ADAPT; ++k)
            if(FD_ISSET(soc_srv[i + k * MAX_SERV], &set))
            {
              //     for(kk=k=0;k<i;++k)kk+=max_srv[i];
              //     kk+=runed[i];
              if(last[i] >= 0 && !rreq[last[i]])
              {
                usleep(20000);
                last[i] = -1;
                continue;
              }
              // DBGL("Select Req..")
              last[i] = CrThread( ((i + k * MAX_SERV) << 16)); // + k);
              // DBGLA("Select Req2.. KeepAliveCount=%d keep_alive_max_fd=%d\n", KeepAliveCount,keep_alive_max_fd)

              if((--j) <= 0) goto ex_loop3;
            }
            else if(FD_ISSET(soc_srv[i + k * MAX_SERV], &er_set))
            {
              debug("Socket error: %u(%u)", soc_port[i], i);
              if(MyTryLock(MutexEr))
              {
                for(kk = 0; kk < MAX_ADAPT; ++kk)
                  if(soc_srv[i + kk * MAX_SERV] > 0)
                  {
                    closesocket(soc_srv[i + kk * MAX_SERV]);
                    soc_srv[i + kk * MAX_SERV] = 0;
                  }
                CreateSrv(i);
                MyUnlock(MutexEr);
              }
            }
      }
      if(KeepAliveList)
      {
        // DBGLA(" j=%d", j)
        MyLock(KeepAliveMutex);
        for(k = 0; k < KeepAliveCount; )
        {
          Req *preq;

          preq = KeepAliveList[k];
          // DBGLA("ka %d %d",k, preq->s);
          if (!preq) break;

          if(FD_ISSET(preq->s, &er_set))
          {
            // DBGLA("ka err %d %d",k, preq->s);
            RemoveAndDelKeepAlive(k);
          }
          else if(FD_ISSET(preq->s, &set))
          {
            // DBGLA("ka select %d %d",k, preq->s);
            RemoveKeepAlive(k);
            CrThreadFunc((TskSrv)KeepAliveWike, preq);
            if((--j) <= 0) break;
          }
          else k++;
        }
        MyUnlock(KeepAliveMutex);
      }

ex_loop3:;

      FreeThreads();
      if(pid_to_wait)
      {
        waitpid(pid_to_wait, (int *)&i, WNOHANG);
        waitpid(0, (int *)&i, WNOHANG);
        pid_to_wait = 0;
      }
    }
  }

//do{
  sleep(1);
//}while(s_aflg&AFL_RESTART);
  CloseServer();
  return 0;
};

