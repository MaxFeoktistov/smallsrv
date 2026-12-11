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

#define DEBUG_VERSION 1

#include "mstring1.h"
#include "vpn.h"


#if defined(VPN_UPDATE_NET) && defined(VPN_WIN)
#define in6_addr in6_addr_w
#define IPv6Addr IPv6Addr_w
#define _TIME_H_
#define _WS2IPDEF_
//#include <winsock2.h>
//#include <ws2tcpip.h>

#include <iphlpapi.h>
//#include <netioapi.h>
#undef in6_addr
#undef IPv6Addr
#endif

#ifdef SEPLOG

#undef debug
#undef AddToLog

#define debug(a...)  sepLog[VPN_LOG]->Ldebug(a)
#define AddToLog(a...)  sepLog[VPN_LOG]->LAddToLog(a)

#endif

const char FmtShortVPN [] = ">>%.256s VPN   in:%llu out:%llu time: %us %s\r\n";



//#include <stdio.h>

EXTERN_C_BEG

#ifndef VPN_WIN
int tuntap_fds[3] = {-1, -1, -1};
#undef INVALID_HANDLE_VALUE
#define INVALID_HANDLE_VALUE (-1)
#define CancelIo(a)
#undef HANDLE
#define HANDLE int
#else
HANDLE tuntap_fds[3] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
OVERLAPPED vpnOverlapped[3];
void  *tap_waitbfr[3];
#endif

#define tun_fd tuntap_fds[0]
#define tap_fd tuntap_fds[1]

#define INDEX_TUN  0
#define INDEX_TAP  1
#define INDEX_CLIENT  2
#define IS_TAP(index)  ( (index) == INDEX_TAP || ((index)==INDEX_CLIENT && TAP_CLIENT) )
#define IS_TUN(index)  ( (index) == INDEX_TUN || ((index)==INDEX_CLIENT && !(TAP_CLIENT) ) )

//const char * TUNTAPNames[3] = {"TUN","TAP","TAP"};
const char * TUNTAPNames[3] = {"tun", "tap", "tap"};
char *vpn_limit_fname = "vpn_limits.dat";

time_t next_save_limits;
const u32 save_limits_interval = 86400;

#ifdef VPN_WIN
char * vpnIfNamesW[3];
char * vpnIfNames[3];
char   vpnIfGuid[3][120];
int   vpnWinIdx[3] = {-1, -1, -1};
char *tundev = "tap0901";
#ifdef  VPN_UPDATE_NET
uint  old_ipv4gw;
int  old_winIfDefIdx = -1;
void  *ipentry[3];
#endif // VPN_UPDATE_NET

struct AsincReadHelper_t
{
  HANDLE hfile;
  HANDLE hevent;
  OVERLAPPED ovd;
  int index;
  int current;
  union {
    short pkt_len;
    uchar pkt[MAX_MTU + 4];
  } u[2];
};
static AsincReadHelper_t * AsincReadHelper[3];

#endif

#define MCAST_DETECT  0xE0
#define MCAST_MASK    0xF0

#define BROADCAST_ANY 0xFFFFffff


VPNclient **vpn_list;

maxFdSet maxVPNset;

int vpn_max;
int vpn_count;
shs_mutex_t vpn_mutex = SHS_MUTEX_INITIALIZER;
#ifdef VPN_LINUX
char *tundev = "/dev/net/tun";
#ifndef USE_TUN_PI
#define TUN_PI  IFF_NO_PI
#else
#define TUN_PI  0
#endif
static int tuntap_flags[3] = {IFF_TUN | TUN_PI, IFF_TAP | IFF_NO_PI, IFF_TAP | IFF_NO_PI };
#endif
int  tuntap_number[3];
char* tuntap_ipv4[3] = {"192.168.111.1", "192.168.112.1"};
char* tuntap_ipv4nmask[3] = {"255.255.255.0", "255.255.255.0"};
u32   tuntap_ipv4a[3];
char* tuntap_ipv6[3] = {"fd00:10:10::1/64", "fd00:10:20::1/64"};
uint tuntap_ipv6plen[3];
addr_v6_t tuntap_ipv6a[3];
addr_v6_t ipv6gw;
uint vpn_rescan_us = 500000;
char* vpn_first_remote_ipc[2] = {"192.168.111.20", "192.168.112.20"};
char* vpn_first_remote_ip6c[2] = {"fd00:10:10::20", "fd00:10:20::20"};
uint vpn_first_remote_ip[2];
addr_v6_t vpn_first_remote_ip6[2];
uint vpn_total_remote_ip[2] = {128, 128} ;
uint vpn_next_remote_ip[2];
//unsigned long long vpn_amask_remote_ip[2];
uint vpn_allocated_remote_ip;
//char* vpn_gwc[2] = {"192.168.111.1","192.168.112.1"};
//uint vpn_gw[2];
//uint vpn_nmask[2];
char *vpn_dns[2] = {"192.168.111.1, 8.8.8.8, 4.4.4.4", "192.168.112.1, 8.8.8.8, 4.4.4.4"};
char *vpn_scripts_up[3]
#ifdef VPN_WIN
  = { "vpn_if_up.bat", "vpn_if_up.bat" //"vpn_if_client_up.bat"
    }
#endif
    ;
char *vpn_scripts_down[3]
#ifdef VPN_WIN
//= {0,0, "vpn_if_client_down.bat"}
#endif
;
VPNclient * vpn_cln_connected;
int  vpn_mtu[3] = {9000, 9000, 9000};

long long vpn_mac[3];

unsigned long long VPNdroped;
unsigned long long VPNsendet;
unsigned long long VPNreceved;
unsigned long long VPNsendet_pkt;
unsigned long long VPNreceved_pkt;

int  rt_fd;

////// Client Vars

char *vpn_remote_host;
int vpn_client_port = 443;
char * vpn_passw = NullString, *vpn_user = NullString;
char vpn_notice[48];
char vpn_opaque[48];
char vpn_realm[32];
uint  vpn_client_ip;
long long vpn_client_mac;
uint client_nmask;
char *client_dns;


VPNUserLimit *vpn_limits;


void OnPktFromIf(uchar *pkt, int i);
//int tun_up(uint index, uint ip, uint mask, uint gw, char *dns, addr_v6_t *ip6, addr_v6_t *gw6);
int tun_up(uint index, uint ip, uint mask, uint gw, char *dns);

int  RunScript(char *cmd)
{
#ifdef VPN_LINUX
  int r = system(cmd);
  if(r == -1) {
    if(errno != 10) debug("vpn: Can't run script '%s' error:%d %s\r\n", cmd, errno, strerror(errno) );
  }
  return r;
#elif defined(VPN_WIN)
  int r;

  DBGLS(cmd);
#if 1
  char *p;
  char dir[256];
  strncpy(dir, cmdline, 254);
  p = strrchr(dir, '\\');
  if(p) {
    if(dir[0] == '"' || dir[0] == '\'') *p++ = dir[0];
    *p = 0;
  }
  else
  {
    GetCurrentDirectory(255, dir);
  }
  r = (int) ShellExecute(0, "runas", "cmd.exe", cmd, dir,
                         (s_flgs[3] & FL3_VPN_SCRKEEP) ? SW_SHOWNORMAL : SW_HIDE);
#else

  ushort dir[256];
  GetCurrentDirectoryW(255, (LPWSTR) dir);

  //ushort wrunas[10];
  //ushort wcmdexe[10];

  //utf2unicode((uchar *) "runas", wrunas);
  //utf2unicode((uchar *) "cmd.exe", wcmdexe);

  r = (int) ShellExecuteW(0, L"runas", L"cmd.exe", (LPCWSTR) cmd, (LPCWSTR) dir,
                          (s_flgs[3] & FL3_VPN_SCRKEEP) ? SW_SHOWNORMAL : SW_HIDE);
#endif

#if 0
  p = strchr(cmd, ' ');
  if(!p) p = "";
  else
  {
    *p++ = 0;
  }
  int r = (int) ShellExecute(0, "runas", cmd, p, dir, SW_SHOWNORMAL /*SW_HIDE !!!*/);
#endif
  if(r < 32)
  {
    int err = GetLastError();
    debug("**** Error run script %s ; error code=%d ; %d %s\r\n", cmd, r, err, strerror(err));
  }
  return r;
#endif
}

char *AddLastPartOfCmd(int index, char *client_ip)
{
    char *p = client_ip + 1;
    addr_v6_t *ip6 = tuntap_ipv6a + index;

    client_ip[0] = 0;
    if(INDEX_CLIENT == index && vpn_cln_connected)
    {
      client_ip[0] = ' ';
      p += IP2S(p, &vpn_cln_connected->sa_c);
    }

    if(ip6->ui[0])
    {
      client_ip[0] = ' ';
      *p++ = ' ';
      p += IPv6S(p, ip6->a);
      p += sprintf(p, "/%u",tuntap_ipv6plen[index]);

      if(INDEX_CLIENT == index && ipv6gw.ui[0])
      {
        *p++ = ' ';
        IPv6S(p, ipv6gw.a);
      }
    }

    return p;
}

int RunDownScript(int index, int ip)
{
  char cmd[512];
  /*
  client_ip[0] = 0;
  char *p = client_ip + 1;

  if(INDEX_CLIENT == index && vpn_cln_connected)
  {
    IP2S(client_ip + 1, &vpn_cln_connected->sa_c);
    client_ip[0] = ' ';
  }
  */


  if(vpn_scripts_down[index] && vpn_scripts_down[index][0])
  {
    char *p = cmd;
#ifdef VPN_LINUX
    p += sprintf(cmd, "%s %s%u %u.%u.%u.%u", vpn_scripts_down[index],
            TUNTAPNames[index], tuntap_number[index],
            ip >> 24, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF
           );
#elif defined(VPN_WIN)
    char  *qt = "";
    if(vpn_scripts_down[index][0] != '"' && strchr(vpn_scripts_down[index], ' ') ) qt = "\"";

#if 0 //def UNICODECMD
    //utf2unicode((uchar *)"/S /%c %s%s%s \"%S\" %u.%u.%u.%u", wfmt);
    wsprintfW((LPWSTR)cmd, L"/S /%c %s%s%s \"%S\" %u.%u.%u.%u",
#else
    p += sprintf(cmd, "/S /%c %s%s%s %u %u.%u.%u.%u \"%s\"",
#endif
              ((s_flgs[3]&FL3_VPN_SCRKEEP) ? 'K' : 'C'),
              qt, vpn_scripts_down[index], qt,
              vpnWinIdx[index],
              ip >> 24, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF, vpnIfNames[index] );

#else // Not VPN_LINUX, not VPN_WIN
#error "TODO: "
#endif
    AddLastPartOfCmd(index, p);
    DBGLS(cmd);

    return RunScript(cmd);
  }
  return 0;
};

#ifdef VPN_LINUX
//int tun_up(uint index, uint ip, uint mask, uint gw, char *dns, addr_v6_t *ip6, addr_v6_t *gw6)
int tun_up(uint index, uint ip, uint mask, uint gw, char *dns)
{
  int aflag = 0;
  int r;
  struct ifreq ifr;
#ifndef AT_ARM
  addr_v6_t *ip6 = tuntap_ipv6a + index;
#endif

  memset(&ifr, 0, sizeof(ifr));

  sprintf(ifr.ifr_name, "%s%u", TUNTAPNames[index], tuntap_number[index]);

  if(ip)
  {

    DBGLS(ifr.ifr_name);

    ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
    ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = ip;
    if( ioctl(rt_fd, SIOCSIFADDR, &ifr)  )
      debug("VPN: can't set IP %X for interface %s: %d %s\r\n", htonl(ip), ifr.ifr_name, errno, strerror(errno) );


    ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
    ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = mask;
    if( ioctl(rt_fd, SIOCSIFNETMASK, &ifr) )
      debug("VPN: can't set netmask %X for interface %s: %d %s\r\n", mask, ifr.ifr_name, errno, strerror(errno) );

    if(~mask)
    {
      ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
      ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = ip | ~mask;
      if( ioctl(rt_fd, SIOCSIFBRDADDR, &ifr) )
        debug("VPN: can't set broadcast address for interface %s: %d %s\r\n", ifr.ifr_name, errno, strerror(errno) );
    }

    if(index == INDEX_CLIENT)
    {
      ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
      ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = gw;
      ioctl(rt_fd, SIOCSIFDSTADDR, &ifr);
    }
    else  aflag |= IFF_BROADCAST;
  }
#ifndef AT_ARM
  if(ip6->ui[0])
  {
    int fd = socket(AF_INET6, SOCK_DGRAM, 0);
    if(fd >= 0)
    {
      struct in6_ifreq ifr6;
      memset(&ifr6, 0, sizeof(ifr6));

      ifr6.ifr6_ifindex = if_nametoindex(ifr.ifr_name); //tuntap_number[index];
      if((int)ifr6.ifr6_ifindex > 0)
      {
        memcpy(&ifr6.ifr6_addr, ip6, sizeof(ifr6.ifr6_addr));
        ifr6.ifr6_prefixlen = tuntap_ipv6plen[index];

        r = ioctl(fd, SIOCSIFADDR, &ifr6);
        if(r < 0)
          debug("VPN: can't set IPv6 for interface %s: %d %s\r\n", ifr.ifr_name, errno, strerror(errno) );

      }
      close(fd);
    }
  }
#endif
  if(vpn_mtu[index] > MIN_MTU)
  {
    ifr.ifr_mtu = vpn_mtu[index];
    if( (r = ioctl(rt_fd, SIOCSIFMTU, &ifr) ) < 0 )
      debug("VPN: can't set MTU interface %s: %d %d %s\r\n", ifr.ifr_name, r, errno, strerror(errno) );
  }
  //ifr.ifr_flags = IFF_UP | IFF_ALLMULTI | IFF_RUNNING | aflag;
  if( (r = ioctl(rt_fd, SIOCGIFFLAGS, &ifr) ) < 0 )
    debug("VPN: can't get flags interface %s: %d %d %s\r\n", ifr.ifr_name, r, errno, strerror(errno) );
  else aflag |= ifr.ifr_flags;

  //    ifr.ifr_flags = IFF_UP | IFF_ALLMULTI | IFF_ECHO | aflag;
  ifr.ifr_flags = IFF_UP | IFF_ALLMULTI | IFF_DYNAMIC  | IFF_MULTICAST // | IFF_BROADCAST
                  | IFF_AUTOMEDIA | aflag;

  if( (r = ioctl(rt_fd, SIOCSIFFLAGS, &ifr) ) )
  {
    debug("VPN: can't UP %X interface %s: %d %d %s\r\n", ifr.ifr_flags, ifr.ifr_name, r, errno, strerror(errno) );
  }

  // TODO: get IPv6

  DBGLA("%u '%s'", index, vpn_scripts_up[index])

  if(vpn_scripts_up[index] && vpn_scripts_up[index][0] )
  {
    char  cmd[600];
    char *p = cmd;

    /*
    char  client_ip[128];
    char *p = client_ip + 1;

    client_ip[0] = 0;
    if(INDEX_CLIENT == index && vpn_cln_connected)
    {
      p += IP2S(p, &vpn_cln_connected->sa_c);
      client_ip[0] = ' ';
      DBGLA("Client %s %s", client_ip + 1, client_ip)
    }

    if(ip6->ui[0])
    {
      client_ip[0] = ' ';
      *p++ = ' ';
      p += IPv6S(p, ip6->a);
      p += sprintf(p, "/%u",tuntap_ipv6plen[index]);

      if(INDEX_CLIENT == index && ipv6gw.ui[0])
      {
        *p++ = ' ';
        IPv6S(p, ipv6gw.a);
      }
    }
    */

    p += sprintf(cmd, "%s %s%u %u.%u.%u.%u %u.%u.%u.%u %u.%u.%u.%u", vpn_scripts_up[index],
                 TUNTAPNames[index], tuntap_number[index],
                 ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF,  ip >> 24,
                 mask & 0xFF,  (mask >> 8) & 0xFF,  (mask >> 16) & 0xFF,   mask >> 24,
                 gw & 0xFF,  (gw >> 8) & 0xFF,  (gw >> 16) & 0xFF,   gw >> 24

    );
    if(index == INDEX_CLIENT)
      p += sprintf(p, " '%s'", ((dns) ? dns : NullString));
    AddLastPartOfCmd(index, p);

    DBGLS(cmd);

    RunScript(cmd);
  }

  return r;
}
#endif

#ifdef VPN_LINUX

int tun_alloc(int index)
{
  struct ifreq ifr;
  int fd, err;
  int r;

  if( (fd = open(tundev, O_RDWR | O_CLOEXEC)) < 0 )
  {
    sleep(5);
    if( (fd = open(tundev, O_RDWR | O_CLOEXEC)) < 0 )
      return -1;
  }
  tuntap_fds[index] = fd;

  memset(&ifr, 0, sizeof(ifr));

  /* Flags: IFF_TUN   - TUN device (no Ethernet headers)
   *        IFF_TAP   - TAP device
   *
   *        IFF_NO_PI - Do not provide packet information
   */
  ifr.ifr_flags =  tuntap_flags[index]; //IFF_TUN;
  sprintf(ifr.ifr_name, "%s%u", TUNTAPNames[index], tuntap_number[index]);

  DBGLS(ifr.ifr_name);

  if( (err = ioctl(fd, TUNSETIFF, (void *) &ifr)) < 0 )
  {
    debug("Can't open tun device %s. %d %d %s", ifr.ifr_name, err, errno, strerror(errno));
    close(fd);
    return err;
  }

  if(rt_fd <= 0) rt_fd = socket( PF_INET, SOCK_DGRAM,  IPPROTO_IP);
  SetCloseExec(rt_fd);
  if( tuntap_flags[index] & IFF_TAP )
  {
    if( (r = ioctl(rt_fd,  SIOCGIFHWADDR, &ifr) ) )
      debug("VPN: can't get hw address interface %s: %d %d %s\r\n", ifr.ifr_flags, ifr.ifr_name, r, errno, strerror(errno) );
    else
    {
      memcpy(vpn_mac + index, ifr.ifr_hwaddr.sa_data, 6);
      DBGLA("Tap MAC: %llX", vpn_mac[index])
    }
  }
#ifndef VPNCLIENT_ONLY
  if(index < 2)
  {
    char *t;
    uint ip = 0, m = 0;

    maxVPNset.Set(fd);
    ip = 0;
    m = 0;
    if(tuntap_ipv4[index] && tuntap_ipv4nmask[index] )
    {
      ip = ConvertIP(t = tuntap_ipv4[index]);
      m = ConvertIP(t = tuntap_ipv4nmask[index]);
      tuntap_ipv4a[index] = ip;
    }

    if(tuntap_ipv6[index] && tuntap_ipv6[index][0] )
    {
      UpdateIPv6(index);
    }

    tun_up(index, ip, m, ip, 0);
  }
#endif
  return fd;
}
#endif

#if defined(VPN_WIN)

//int get_guid(const char *src_name, char *ret_bfr)
int get_guid(int index, char *ret_bfr)
{

  HKEY  adapter_key;
  HKEY unit_key;
  LONG  status;
  DWORD len;
  DWORD data_type;
  HKEY network_connections_key;

  HKEY connection_key;

  char enum_name[300];

  char component_id[256];
  BYTE net_cfg_instance_id[256];
  BYTE name_data[256];
  char name[200];
  char connections_str[256];

  int  i = 0;
  int  ii = 0;
  int  n;
  char *p;
  int r = 0;


  if (RegOpenKeyEx( HKEY_LOCAL_MACHINE, ADAPTER_KEY, 0, KEY_READ, &adapter_key) != ERROR_SUCCESS)
  {
    DBGL("ADAPTER not open")
    return 0;
  }
  if (RegOpenKeyEx( HKEY_LOCAL_MACHINE, NETWORK_CONNECTIONS_KEY, 0, KEY_READ, &network_connections_key) == ERROR_SUCCESS)
  {
    n = sprintf(enum_name, "%s\\", ADAPTER_KEY);
    DBGLS(enum_name)
    while(1)
    {
      len = sizeof(enum_name) - n;
      status = RegEnumKeyEx( adapter_key, i, enum_name + n, &len, NULL, NULL, NULL, NULL);

      if (status == ERROR_NO_MORE_ITEMS) break;
      // DBGLA("enum %s %X", enum_name, status )

      if (status == ERROR_SUCCESS)
      {
        if( RegOpenKeyEx( HKEY_LOCAL_MACHINE, enum_name, 0, KEY_READ, &unit_key) == ERROR_SUCCESS)
        {
          //            DBGL("")
          len = sizeof(component_id);
          if(
            (
              RegQueryValueEx( unit_key, "ComponentId", NULL, &data_type, (LPBYTE)component_id, &len) == ERROR_SUCCESS &&
              data_type == REG_SZ
              && (p = strcasestr(component_id, tundev) )
              && (p == component_id || p[-1] == '\\' )
              //&& p[3]<='9'
            ) ||
            (
              RegQueryValueEx( unit_key, "DriverDesc", NULL, &data_type, (LPBYTE)component_id, &len) == ERROR_SUCCESS &&
              data_type == REG_SZ &&
              strcasestr(component_id, "TAP-Windows")
            )
          )
          {
            DBGLA("found %s!", component_id)
            len = sizeof(net_cfg_instance_id);
            if(RegQueryValueEx( unit_key, "NetCfgInstanceId", NULL, &data_type, net_cfg_instance_id, &len)  == ERROR_SUCCESS &&
                data_type == REG_SZ)
            {
              RegCloseKey(unit_key);
              sprintf(connections_str, "%s\\%s\\Connection", NETWORK_CONNECTIONS_KEY, net_cfg_instance_id);
              //DBGLS(connections_str)
              if( RegOpenKeyEx( HKEY_LOCAL_MACHINE, connections_str, 0, KEY_READ, &connection_key) == ERROR_SUCCESS )
              {
                len = sizeof(name_data);
                status = RegQueryValueExW( connection_key, L"Name", NULL, &data_type, (LPBYTE) name_data, &len);
                RegCloseKey(connection_key);
                DBGLA("Open key ok, QueryValue = %X len=%u %X %X", status, len, DWORD_PTR(name_data[0]), DWORD_PTR(name_data[1]) )

                if (status != ERROR_SUCCESS || data_type != REG_SZ)
                {
                  DBGLA("Error read registry key: %s\\Name",  connections_str);
                }
                else
                {

                  //WideCharToMultiByte(CP_UTF8, 0, (WCHAR *)name_data, -1, name, sizeof(name), NULL, NULL);
                  WideCharToMultiByte(CP_ACP, 0, (WCHAR *)name_data, -1, name, sizeof(name), NULL, NULL);

                  DBGLA("name = '%s'", name)

                  int llen = strlen(name);


                  if( vpnIfNames[index] && vpnIfNames[index][0] &&
                      ( !strcasecmp((char *)name, vpnIfNames[index]) ) )
                  {
                    strncpy(ret_bfr, (char *)net_cfg_instance_id, 120);
                    r = 1;
                    if (vpnIfNamesW[index] != (vpnIfNames[index] + llen + 4))
                      goto lbInitName;
                    break;
                  }
                  else {

                    if(ii == tuntap_number[index])
                    {
lbInitName:
                      vpnIfNames[index] = (char *) malloc(llen + 8 + len);
                      vpnIfNamesW[index] = vpnIfNames[index] + llen + 4;
                      strcpy(vpnIfNames[index], name);
                      strncpy(ret_bfr, (char *) net_cfg_instance_id, 120);
                      memcpy(vpnIfNamesW[index], name_data, len);
                      vpnIfNamesW[index][len] = 0;

                      DBGLA("index = %u %lX len=%d %llX", index, (long) vpnIfNamesW[index], len, DDWORD_PTR(vpnIfNamesW[index][0]))

                      r = 1;
                      break;
                    }
                    ii++;
                  }
                }
              }
              else
              {

                DBGLA("Error opening registry key: %s",  connections_str);

              }

            }
          }
        }
        else
        {
          DBGLA("Cant open key %s %X", enum_name, status )
        }
      }
      i++;
    }
    RegCloseKey(network_connections_key);
  }
  // lb_close_ad:
  RegCloseKey(adapter_key);

  return r;
}

const char * windevdir[] = {
  USERMODEDEVICEDIR,
  SYSDEVICEDIR,
  USERDEVICEDIR
};
HANDLE win_tun_open(int index)
{
  HANDLE h;
  DWORD len;
  char *guid = vpnIfGuid[index];
  char path[256];

  if(! get_guid(index, guid) )
  {
    debug("Can't get GUID of %u", index);
    return INVALID_HANDLE_VALUE;
  }


  sprintf(path, USERMODEDEVICEDIR "%s" TAP_WIN_SUFFIX, guid);


  DBGLA("Using device interface: %s", path);

  h = CreateFileA(path,
                  //MAXIMUM_ALLOWED,//
                  GENERIC_READ | GENERIC_WRITE,
                  0,         /* was: FILE_SHARE_READ */
                  //&secat
                  0, OPEN_EXISTING, FILE_ATTRIBUTE_SYSTEM | FILE_FLAG_OVERLAPPED, 0);
  if (h != INVALID_HANDLE_VALUE)
  {
    SECURITY_ATTRIBUTES sa;
    SECURITY_DESCRIPTOR sd;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = TRUE;
    if (!InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION))
    {
      debug("initialize security descriptor failed\r\n");
    }
    else if (!SetSecurityDescriptorDacl(&sd, TRUE, NULL, FALSE)) {
      debug("Set security descriptor dacl failed\r\n");
    }
    else  SetKernelObjectSecurity(h, DACL_SECURITY_INFORMATION, &sd);

    // get info from the fd
    {
      ULONG info[3];
      if (DeviceIoControl(h, TAP_WIN_IOCTL_GET_VERSION, info, sizeof(info), &info, sizeof(info), &len, NULL))
      {
        debug("%s:%s: TAP-Windows Driver Version %d.%d %s\r\n", vpnIfNames[index], guid, (int)info[0], (int)info[0], (info[2] ? "(DEBUG)" : NullString));
      } else {
        debug("%s:%s: Device io control GET_VERSION failed\r\n", vpnIfNames[index], guid);
      }
    }
  }
  else
  {
    int err;
    err = GetLastError();
    debug("Can't open device: %s; Error code:%d %s", path, err, strerror(err));
  }

  return h;

}


HANDLE tun_alloc(int index)
{
  HANDLE h = win_tun_open( index ); //vpnIfNames[index]);
  char *t;
  if(h != INVALID_HANDLE_VALUE && index != INDEX_CLIENT)
  {
    uint ip = 0;
    uint m = 0;
    DBGLA("%d %lX", index, (long)h)

    tuntap_fds[index] = h;

    if(tuntap_ipv4[index] && tuntap_ipv4nmask[index] )
    {
      ip = ConvertIP(t = tuntap_ipv4[index]);
      m = ConvertIP(t = tuntap_ipv4nmask[index]);
      tuntap_ipv4a[index] = ip;
    }

#ifndef VPNCLIENT_ONLY
    if(index < 2)
    {
      if(tuntap_ipv6[index] && tuntap_ipv6[index][0] )
      {
        UpdateIPv6(index);
      }
      tun_up(index, ip, m, ip, 0);
    }
#endif
  }
  return h;
};



void AsincReadServCB(AsincReadHelper_t *thi)
{
  int next = thi->current ^ 1;
  DWORD len;
  if(GetOverlappedResult(thi->hfile, &thi->ovd, &len, 0) )
  {
    ResetEvent(thi->hevent);
    memset(&thi->ovd, 0, offset(OVERLAPPED, hEvent));
    ReadFile(thi->hfile, thi->u[next].pkt + 2, MAX_MTU, 0, &thi->ovd);
    thi->u[thi->current].pkt_len = len;
    OnPktFromIf(thi->u[thi->current].pkt, thi->index);
    thi->current = next;
  }
}

void AsincReadClientCB(AsincReadHelper_t *thi)
{
  int next = thi->current ^ 1;
  DWORD len = 0;
  if(GetOverlappedResult(thi->hfile, &thi->ovd, &len, 0) )
  {
    ResetEvent(thi->hevent);
    memset(&thi->ovd, 0, offset(OVERLAPPED, hEvent));
    if(vpn_cln_connected)
    {
      ReadFile(thi->hfile, thi->u[next].pkt + 2, MAX_MTU, 0, &thi->ovd);
      thi->u[thi->current].pkt_len = len;
      vpn_cln_connected->Send(thi->u[thi->current].pkt, len + 2);
    }
    thi->current = next;
  }
}

static void AddAsincCB(int index)
{
  AsincReadHelper_t *p;
  if(! AsincReadHelper[index])
  {
    p = (AsincReadHelper_t *) malloc(sizeof(AsincReadHelper_t));
    if(p)
    {
      p->index = index;
      p->hevent = CreateEvent(NULL, FALSE, FALSE, NULL);
      AddASyncIO( (index == INDEX_CLIENT) ?
                  (tfASyncIOHelperCB) AsincReadClientCB :
                  (tfASyncIOHelperCB) AsincReadServCB, p, p->hevent);
      AsincReadHelper[index] = p;
lbInitRead:
      p->current = 0;
      p->hfile = tuntap_fds[index];
      memset(&p->ovd, 0, offset(OVERLAPPED, hEvent));
      p->ovd.hEvent = p->hevent;
      ReadFile(p->hfile, p->u[0].pkt + 2, MAX_MTU, 0, &p->ovd);
    }
  }
  else
  {
    p = AsincReadHelper[index];
    ResetEvent(p->hevent);
    goto lbInitRead;
  }
}


#ifdef  VPN_UPDATE_NET

int GetAdapterIdxFromList(int ifs)
{
  IP_ADAPTER_ADDRESSES *p;
  IP_ADAPTER_ADDRESSES *pp;
  int ret = -1;
  ULONG bsize = 0x10000;
  ULONG r;

  pp = p = (IP_ADAPTER_ADDRESSES *) malloc(0x10000);
  DBGLA("Malloc return %lX", (long) p )
  r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_ALL_INTERFACES, NULL, p, &bsize);
  if(r == NO_ERROR) {
    while(p)
    {
      DBGLA("%u %s %s", p->IfIndex, p->AdapterName, vpnIfGuid[ifs]);
      if(!stricmp(p->AdapterName, vpnIfGuid[ifs])) // vpnIfNames[ifs]))
      {
        DBGLA("Interface found!!! %u", p->IfIndex)
        ret = p->IfIndex;
        break;
      }
      p = p->Next;
    }
  }
  else
  {
    debug("*****ERROR: Can't get list of Windows addapter %d %s %u", r, strerror(r), ifs);
  }

  free(pp);
  return ret;

}

// Declare the function (not in public headers)
typedef DWORD (WINAPI *SetAdapterIpAddressFunc)(
  LPWSTR AdapterName,    // Adapter GUID (e.g., L"{XXXXXX-XXXX...}")
  ULONG IPAddress,        // IP as 32-bit uint (inet_addr format)
  ULONG SubnetMask       // Subnet as 32-bit uint
);

static HMODULE hIphlpapi;
void SetIPWithUndocumented(int ifs, u32 ip, u32 mask)
{

  if (!hIphlpapi)
    hIphlpapi = LoadLibraryA("iphlpapi.dll");
  if (!hIphlpapi) {
    debug("*****ERROR: Failed to load iphlpapi.dll\n");
    return;
  }

  SetAdapterIpAddressFunc SetAdapterIpAddress =
    (SetAdapterIpAddressFunc)GetProcAddress(hIphlpapi, "SetAdapterIpAddress");
  if (!SetAdapterIpAddress) {
    debug("*****ERROR: SetAdapterIpAddress not found in iphlpapi.dll\n");
    return;
  }

  // Call the function
  int lst = SetAdapterIpAddress((LPWSTR) vpnIfNamesW[ifs], ip, ip & mask);
  if (lst == NO_ERROR) {
    debug("IP set successfully!\n");
  } else {
    debug("*****ERROR: Failed to set IP (Error: %d %s) ifs:%u %X %X %X %llX\n", lst, strerror(lst), ifs, ip, mask, ip & mask, DDWORD_PTR(vpnIfNamesW[ifs][0]));
  }

}


//typedef VOID  (*PFN_InitializeUnicastIpAddressEntry)(MIB_UNICASTIPADDRESS_ROW*);
typedef DWORD (WINAPI *PFN_CreateUnicastIpAddressEntry)(const MIB_UNICASTIPADDRESS_ROW*);
//typedef VOID  (*PFN_InitializeIpForwardEntry)(MIB_IPFORWARD_ROW2*);
typedef DWORD (WINAPI  *PFN_CreateIpForwardEntry2)(const MIB_IPFORWARD_ROW2*);
typedef DWORD (WINAPI  *PFN_GetBestRoute2)(
    NET_LUID *InterfaceLuid,
    NET_IFINDEX InterfaceIndex,
    const SOCKADDR_INET *SourceAddress,
    const SOCKADDR_INET *DestinationAddress,
    ULONG AddressSortOptions,
    MIB_IPFORWARD_ROW2 *BestRoute,
    SOCKADDR_INET *BestSourceAddress
);
typedef DWORD (WINAPI *PFN_DeleteIpForwardEntry2)(const MIB_IPFORWARD_ROW2 *Row);
typedef DWORD (WINAPI *PFN_DeleteUnicastIpAddressEntry)(const MIB_UNICASTIPADDRESS_ROW *Row);

PFN_CreateUnicastIpAddressEntry     pCreateAddr;
PFN_CreateIpForwardEntry2           pCreateRoute;
PFN_DeleteIpForwardEntry2           pDelRoute;
PFN_DeleteUnicastIpAddressEntry     pDelAddr;
PFN_GetBestRoute2                   pGetBest2;

u8 VPNifState[4];

enum {
  VPNIFST_IP  = 1,
  VPNIFST_GW  = 2,
  VPNIFST_BP  = 4,
  VPNIFST_IP6 = 8,
  VPNIFST_GW6 = 0x10,
  VPNIFST_BP6 = 0x20,
};

struct VpnIpv6State {

    MIB_IPFORWARD_ROW2 bypassRoute; // Точечный маршрут /128 до VPN-сервера через физический шлюз
    MIB_IPFORWARD_ROW2 defaultRoute; // Маршрут ::/0 в VPN-интерфейс
//    MIB_UNICASTIPADDRESS_ROW clientAddr; // Назначенный IPv6-адрес на VPN-интерфейсе
};

void SetupUNICASTIPADDRESS(int ifs, MIB_UNICASTIPADDRESS_ROW &addrRow)
{
  memset(&addrRow, 0, sizeof(addrRow));

  addrRow.InterfaceIndex = vpnWinIdx[ifs];
  addrRow.Address.si_family = AF_INET6;
  memcpy(&addrRow.Address.Ipv6.sin6_addr, tuntap_ipv6a + ifs, sizeof(addrRow.Address.Ipv6.sin6_addr));
  addrRow.OnLinkPrefixLength = tuntap_ipv6plen[ifs];
  addrRow.ValidLifetime = 0xFFFFFFFF;
  addrRow.PreferredLifetime = 0xFFFFFFFF;
  addrRow.DadState = 4;
}


int AddIP2If(int ifs, uint ip, uint mask)
{
  ULONG IfIndex;
  ULONG NTEInstance;
  int lst;
  addr_v6_t *ip6 = tuntap_ipv6a + ifs;


  DBGLA("%d %X %X %s", ifs, DWORD_PTR(vpnIfNamesW[ifs][0]), DWORD_PTR(vpnIfNamesW[ifs][8]), vpnIfNamesW[ifs])
  //DBGLA("%d %lX",ifs, (long) vpnIfNamesW[ifs])

  IfIndex = vpnWinIdx[ifs];
  if((int)IfIndex < 0) {
    IfIndex = GetAdapterIdxFromList(ifs);
    vpnWinIdx[ifs] = IfIndex;
  }

  if((int)IfIndex < 0)
  {
    if((lst = GetAdapterIndex((LPWSTR) vpnIfNamesW[ifs], &IfIndex)) != NO_ERROR)
    {
      //lst = GetLastError();
      debug("*****ERROR: Can't get index of TAP-Windows addapter %d %s %d", lst, strerror(lst), ifs);
      return -1;
    }

    vpnWinIdx[ifs] = IfIndex;
  }

  if( (lst = AddIPAddress( ip, mask, IfIndex,  (PULONG) (ipentry + ifs), &NTEInstance))  != NO_ERROR)
  {
    debug("Warning: Can't set IP for TAP-Windows addapter %d %s", lst, strerror(lst));
    SetIPWithUndocumented(ifs, ip, mask);

    //return -1;
  }
  else
    VPNifState[ifs] |= VPNIFST_IP;

#ifdef USE_IPV6
  if(ip6->ui[0])
  {
    MIB_UNICASTIPADDRESS_ROW addrRow;
    DWORD res;

    if (!hIphlpapi) {
      hIphlpapi = LoadLibraryA("iphlpapi.dll");
      if (!hIphlpapi) return -2;
    }

    if(! pCreateAddr )  pCreateAddr = (PFN_CreateUnicastIpAddressEntry)GetProcAddress(hIphlpapi, "CreateUnicastIpAddressEntry");
    if(! pCreateRoute)  pCreateRoute = (PFN_CreateIpForwardEntry2)GetProcAddress(hIphlpapi, "CreateIpForwardEntry2");
    if(! pDelRoute) pDelRoute = (PFN_DeleteIpForwardEntry2)GetProcAddress(hIphlpapi, "DeleteIpForwardEntry2");
    if(! pDelAddr ) pDelAddr  = (PFN_DeleteUnicastIpAddressEntry)GetProcAddress(hIphlpapi, "DeleteUnicastIpAddressEntry");
    if(! pGetBest2) pGetBest2    = (PFN_GetBestRoute2)GetProcAddress(hIphlpapi, "GetBestRoute2");

    if (!pCreateAddr) {
      return -2;
    }

    SetupUNICASTIPADDRESS(ifs, addrRow);

    res = pCreateAddr(&addrRow);
    if(res != NO_ERROR && res != ERROR_OBJECT_ALREADY_EXISTS) {
      return -2;
    }
    VPNifState[ifs] |= VPNIFST_IP6;
  }
#endif // USE_IPV6

  return 0;
}

int DelIPAddres(int ifs)
{
  int lst;
  int ret = 0;

  if(VPNifState[ifs] & VPNIFST_IP)
  {
    if(ipentry[ifs])
    {
      if((lst = DeleteIPAddress((ULONG)(ipentry[ifs]))) != NO_ERROR)
      {
        //lst = GetLastError();
        debug("*****ERROR: Can't delete IP from TAP-Windows addapter %d %s", lst, strerror(lst));
        ret = 1;
      }
      else ipentry[ifs] = 0;
    }
    VPNifState[ifs] &= ~VPNIFST_IP;
  }

#ifdef USE_IPV6
  if((VPNifState[ifs] & VPNIFST_IP6) && pDelAddr)
  {
    MIB_UNICASTIPADDRESS_ROW addrRow;

    SetupUNICASTIPADDRESS(ifs, addrRow);

    if(pDelAddr(&addrRow) != NO_ERROR)
      ret |= 2;
    VPNifState[ifs] &= ~VPNIFST_IP6;
  }
#endif
  return -ret;
}

uint UpdateDefaultGW(uint gw, uint vpn_server_ip, int isRemove)
{
  MIB_IPFORWARDTABLE  t1;
  MIB_IPFORWARDTABLE *pt;
  DWORD dwSize = 0;
  DWORD dwRetVal = 0;
  int i;
  u32 ret = -1;
  int def_gw_idx = -1;
  int vpn_server_gw_idx = -1;
  MIB_IPFORWARDROW Route;

  GetIpForwardTable(&t1, &dwSize, 0);
  if(!dwSize) {
    DBGLA("Error get size\n");
    return -1;
  }

  pt = (MIB_IPFORWARDTABLE *) malloc(dwSize);
  if(pt) {
    if((dwRetVal = GetIpForwardTable(pt, &dwSize, 0)) == NO_ERROR)
    {
      for (i = 0; i < (int) pt->dwNumEntries; i++)
      {
        if(
          (!pt->table[i].dwForwardDest) &&
          (!pt->table[i].dwForwardMask) &&
          pt->table[i].dwForwardNextHop
        )
        {
          ret = pt->table[i].dwForwardNextHop;
          def_gw_idx = i;
          memcpy(&Route, pt->table + i, sizeof(Route));

          if(gw != pt->table[i].dwForwardNextHop && !isRemove)
          {
            old_ipv4gw = pt->table[i].dwForwardNextHop;
            old_winIfDefIdx = pt->table[i].dwForwardIfIndex;
          }

          DBGLA("Found default GW: ForwardType=%d  dwForwardProto=%u\r\n"
                "dwForwardMetric1=%u dwForwardMetric2=%u dwForwardMetric3=%u dwForwardMetric4=%u dwForwardMetric5=%u dwForwardAge=%u dwForwardNextHopAS=%u",
                pt->table[i].dwForwardType,
                pt->table[i].dwForwardProto,
                pt->table[i].dwForwardMetric1,
                pt->table[i].dwForwardMetric2,
                pt->table[i].dwForwardMetric3,
                pt->table[i].dwForwardMetric4,
                pt->table[i].dwForwardMetric5,
                pt->table[i].dwForwardAge,
                pt->table[i].dwForwardNextHopAS
               )
          if(vpn_server_gw_idx >= 0)
            break;
        }
        else if(pt->table[i].dwForwardDest == vpn_server_ip) {
          vpn_server_gw_idx = i;

          DBGLA("Found us GW: ForwardType=%d dwForwardProto=%u\r\n"
                "dwForwardMetric1=%u dwForwardMetric2=%u dwForwardMetric3=%u dwForwardMetric4=%u dwForwardMetric5=%u",
                pt->table[i].dwForwardType,
                pt->table[i].dwForwardProto,
                pt->table[i].dwForwardMetric1,
                pt->table[i].dwForwardMetric2,
                pt->table[i].dwForwardMetric3,
                pt->table[i].dwForwardMetric4,
                pt->table[i].dwForwardMetric5
               )

          if(def_gw_idx >= 0)
            break;
        }
      }

      if(def_gw_idx < 0) {

        memset(&Route, 0, sizeof(Route));
        Route.dwForwardNextHop = gw;
        Route.dwForwardType = MIB_IPROUTE_TYPE_INDIRECT;
        Route.dwForwardProto = MIB_IPPROTO_NETMGMT;
        Route.dwForwardMetric1 = 36;

        Route.dwForwardIfIndex = (isRemove) ? old_winIfDefIdx : vpnWinIdx[INDEX_CLIENT];

        if(isRemove && old_winIfDefIdx < 0) {
          debug("*****Error: Default GW not found %d %d", pt->dwNumEntries, dwSize);
          goto lb_free;
        }

        debug("*****WARNING: Default GW not found %d %d", pt->dwNumEntries, dwSize);

        if((dwRetVal = CreateIpForwardEntry(&Route)) != NO_ERROR)
        {
          debug("*****ERROR: Can't add route record for default GW %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
        }

        if (isRemove || !vpn_server_ip)
          goto lb_free;
      }

      if(vpn_server_ip)
      {
        if(vpn_server_gw_idx >= 0)
        {
          if(isRemove) {
            if((dwRetVal = DeleteIpForwardEntry(pt->table + vpn_server_gw_idx)) != NO_ERROR)
            {
              debug("*****ERROR: Can't delete route record for VPN IP %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
            }
          }
          else if(pt->table[vpn_server_gw_idx].dwForwardNextHop != old_ipv4gw)
          {
            if(def_gw_idx >= 0) {

              MIB_IPFORWARDROW Route2;
              memcpy(&Route2, pt->table + vpn_server_gw_idx, sizeof(Route2));

              pt->table[vpn_server_gw_idx].dwForwardNextHop = old_ipv4gw;
              pt->table[vpn_server_gw_idx].dwForwardIfIndex = def_gw_idx;

              if((dwRetVal = SetIpForwardEntry(pt->table + vpn_server_gw_idx)) != NO_ERROR)
              {
                debug("*****Warning: Can't change route record for VPN IP %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
                if((dwRetVal = DeleteIpForwardEntry(&Route2)) != NO_ERROR)
                  debug("*****ERROR: Can't delete VPN server route record %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
                if((dwRetVal = CreateIpForwardEntry(pt->table + vpn_server_gw_idx)) != NO_ERROR)
                  debug("*****ERROR: Can't add route record for VPN server  %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
              }
            }
          }
        }
        else
        {
          Route.dwForwardMask = ~0;
          Route.dwForwardDest = vpn_server_ip;

          if((dwRetVal = CreateIpForwardEntry(&Route)) != NO_ERROR)
          {
            debug("*****ERROR: Can't add route record for us GW %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
            goto lb_free;
          }
        }
      }

      if(def_gw_idx >= 0 && pt->table[def_gw_idx].dwForwardNextHop != gw)
      {
        memcpy(&Route, pt->table + def_gw_idx, sizeof(Route));

        pt->table[def_gw_idx].dwForwardIfIndex = (isRemove) ? old_winIfDefIdx
            : vpnWinIdx[INDEX_CLIENT];
        pt->table[def_gw_idx].dwForwardNextHop = gw;

        if((dwRetVal = SetIpForwardEntry(pt->table + def_gw_idx)) != NO_ERROR)
        {
          DBGLA("Warning: Can't change default GW %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);

          if((dwRetVal = DeleteIpForwardEntry(&Route)) != NO_ERROR)
          {
            debug("*****ERROR: Can't delete default route record %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
          }
          if((dwRetVal = CreateIpForwardEntry(pt->table + def_gw_idx)) != NO_ERROR)
          {
            debug("*****ERROR: Can't add route record for default GW %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
          }
        }
      }
    }
    else
    {
      debug("*****ERROR: Can't get route table %d %s %d", dwRetVal, strerror(dwRetVal), dwSize);
      goto lb_free;
    }

lb_free:
    free(pt);
  }

  return ret;
}

#ifdef USE_IPV6

MIB_IPFORWARD_ROW2 oldIPv6Route;
MIB_IPFORWARD_ROW2 usIPv6Route;

void SetupIPFORWARD_ROW2(MIB_IPFORWARD_ROW2 *row, addr_v6_t *gw6, addr_v6_t *nh)
{
    //memset(row, 0, sizeof(*row));
    row->ValidLifetime = 0xFFFFFFFF;
    row->PreferredLifetime = 0xFFFFFFFF;
    row->Metric = 1;
    row->Protocol = 3; // MIB_IPPROTO_NETMGMT
    row->SitePrefixLength = 255;
    row->AutoconfigureAddress = TRUE;
    row->Immortal = TRUE;
    row->DestinationPrefix.Prefix.si_family = AF_INET6;
    if (gw6)
      memcpy(& row->DestinationPrefix.Prefix.Ipv6.sin6_addr, gw6, sizeof(row->DestinationPrefix.Prefix.Ipv6.sin6_addr));
    if(nh) {
      row->NextHop.si_family = AF_INET6;
      memcpy(&row->NextHop.Ipv6.sin6_addr, nh, sizeof(row->NextHop.Ipv6.sin6_addr));
    }
}

uint UpdateDefaultGW6(addr_v6_t *vpn_server_ip)
{
  DWORD res;

  if(!pCreateRoute)
    return -1;

  if(ipv6gw.ui[0])
  {
    MIB_IPFORWARD_ROW2 routeRow;

    if (vpn_server_ip && pGetBest2)
    {
      SOCKADDR_INET dstAddr, bestSrc;

      memset(&dstAddr, 0, sizeof(dstAddr));
      dstAddr.si_family = AF_INET6;
      memcpy(&dstAddr.Ipv6.sin6_addr, vpn_server_ip, sizeof(dstAddr.Ipv6.sin6_addr));  ;

      if (pGetBest2(NULL, 0, NULL, &dstAddr, 0, &oldIPv6Route, &bestSrc) == NO_ERROR) {

        memcpy(&usIPv6Route, &oldIPv6Route, sizeof(usIPv6Route) );
        SetupIPFORWARD_ROW2(&usIPv6Route, vpn_server_ip, 0);

        usIPv6Route.DestinationPrefix.PrefixLength = 128; // Точечный маршрут /128

        res = pCreateRoute(&usIPv6Route);
        if (res == NO_ERROR || res == ERROR_OBJECT_ALREADY_EXISTS) {
          VPNifState[2] |= VPNIFST_BP6;
        }
        else {
          debug("*****ERROR: Can't add route record for VPN IPv6 GW %d %s", res, strerror(res));
          return -2;
        }
      }
    }

    memset(&routeRow, 0, sizeof(routeRow));
    SetupIPFORWARD_ROW2(&usIPv6Route, 0, &ipv6gw);
    routeRow.InterfaceIndex = vpnWinIdx[2];
    res = pCreateRoute(&routeRow);
    if (res != NO_ERROR && res != ERROR_OBJECT_ALREADY_EXISTS) {

      debug("*****ERROR: Can't add route record for default IPv6 GW %d %s", res, strerror(res));
      return -3;
    }
    VPNifState[2] |= VPNIFST_GW6;
  }

  return 0;
}

int RestoreGW6()
{
  MIB_IPFORWARD_ROW2 routeRow;

  if(!pDelRoute)
    return -1;

  if (VPNifState[2] & VPNIFST_GW6)
  {
    memset(&routeRow, 0, sizeof(routeRow));
    SetupIPFORWARD_ROW2(&usIPv6Route, 0, &ipv6gw);
    routeRow.InterfaceIndex = vpnWinIdx[2];

    pDelRoute(&routeRow);
    VPNifState[2] &= ~VPNIFST_GW6;
  }

  if (VPNifState[2] & VPNIFST_BP6)
  {
    pDelRoute(&usIPv6Route);
    VPNifState[2] &= ~VPNIFST_BP6;
  }

  return 0;
}

#endif // USE_IPV6
#endif // VPN_UPDATE_NET

int tun_up(uint index, uint ip, uint mask, uint gw, char *dns)
{

  DWORD len;
  ULONG x;
  HANDLE handle = tuntap_fds[index];
  int r;
  int lst;
  DWORD ep[4];

  DBGLA("index = %u ip=%X mask=%X gw=%X", index, ip, mask, gw);

  if(ip)
  {
    if( IS_TAP(index) )
    {
      DBGLA("TAP %u", index)
      if(ip) {
        /* We will answer DHCP requests with a reply to set IP/subnet to these values */
        ep[0] = ip;
        ep[1] = mask;
        ep[2] = gw;
        ep[3] = 0x7FFFffff;

        if(!DeviceIoControl(handle, TAP_WIN_IOCTL_CONFIG_DHCP_MASQ, ep, sizeof(ep), ep, sizeof(ep), &len, NULL))
        {

          lst = GetLastError();

          debug("*****ERROR: The TAP-Windows driver rejected a call to set TAP_WIN_IOCTL_CONFIG_DHCP_MASQ mode %d %s", lst, strerror(lst));
        }
      }

      if(!DeviceIoControl(handle, TAP_WIN_IOCTL_GET_MAC, &vpn_mac[index], 6, &vpn_mac[index], 6, &len, NULL))
      {
        lst = GetLastError();
        debug("ERROR: The TAP-Windows driver rejected a call to get TAP_WIN_IOCTL_GET_MAC  %d %s", lst, strerror(lst));
      }
    }
    else //if(ip == gw)
    {
      ep[0] = ip;
      ep[1] = ip & mask;
      ep[2] = mask;

      DBGLA("TUN server %u", index)

      if(!DeviceIoControl(handle, TAP_WIN_IOCTL_CONFIG_TUN, ep, 12, ep, 12, &len, NULL))
      {
        lst = GetLastError();
        debug("****Setting device to TAP_WIN_IOCTL_CONFIG_TUN failed %d %d %s\r\n", r, lst, strerror(lst) );
      }

    }
#if 0
    else // tun ip!=gw
    {
      ep[0] = ip;
      ep[1] = gw;
      // ep[2] = mask;

      if(!DeviceIoControl(handle, TAP_WIN_IOCTL_CONFIG_POINT_TO_POINT, ep, 8, ep, 8, &len, NULL))
      {
        lst = GetLastError();
        debug("****Setting device to CONFIG_POINT_TO_POINT failed %d %s\r\n", lst, strerror(lst) );
      }
    }
#endif
  }

  // set to connected
  x = 1;
  if((r = DeviceIoControl(handle, TAP_WIN_IOCTL_SET_MEDIA_STATUS, &x, sizeof(x), &x, sizeof(x), &len, NULL)))
  {
    debug("Setting device to CONNECTED\r\n");
  } else {
    lst = GetLastError();
    debug("*****Setting device to CONNECTED failed %d %d %s\r\n", r, lst, strerror(lst) );
    return -1;
  }

#ifdef  VPN_UPDATE_NET


  if(index == INDEX_CLIENT)
  {
    // Client
    if(s_flgs[3] & FL3_VPNCL_FIXIP)
      AddIP2If(index, ip, mask);
    if(s_flgs[3] & FL3_VPNCL_UPDRT)
    {
      if(gw)
        UpdateDefaultGW(gw, GetIPv4(&vpn_cln_connected->sa_c), 0);
      if(ipv6gw.ui[0])
        UpdateDefaultGW6(GetIPv6(&vpn_cln_connected->sa_c));
    }

  }
  else
  {
    if(s_flgs[3] & FL3_VPNSR_FIXIP)
      AddIP2If(index, ip, mask);
  }

#endif // VPN_UPDATE_NET

  if(vpn_scripts_up[index] && vpn_scripts_up[index][0] )
  {
    char  *qt = NullString;
    char  cmd[600];
    char  *p = cmd;


    /*
    char  client_ip[128];
    char *p = client_ip + 1;
    addr_v6_t *ip6 = tuntap_ipv6a + index;

    client_ip[0] = 0;
    if(INDEX_CLIENT == index && vpn_cln_connected)
    {
      client_ip[0] = ' ';
      p += IP2S(p, &vpn_cln_connected->sa_c);
    }

    if(ip6->ui[0])
    {
      client_ip[0] = ' ';
      *p++ = ' ';
      p += IPv6S(p, ip6->a);
      p += sprintf(p, "/%u",tuntap_ipv6plen[index]);

      if(INDEX_CLIENT == index && ipv6gw.ui[0])
      {
        *p++ = ' ';
        IPv6S(p, ipv6gw.a);
      }
    }
    */


    if(vpn_scripts_up[index][0] != '"' && strchr(vpn_scripts_up[index], ' ') ) qt = "\"";

    p += sprintf(cmd, "/S /%c %s%s%s %u %u.%u.%u.%u %u.%u.%u.%u %u.%u.%u.%u \"%s\"",
                 ((s_flgs[3]&FL3_VPN_SCRKEEP) ? 'K' : 'C'),
                 qt, vpn_scripts_up[index], qt,
                 vpnWinIdx[index],
                 ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF,  ip >> 24,
                 mask & 0xFF,  (mask >> 8) & 0xFF,  (mask >> 16) & 0xFF,   mask >> 24,
                 gw & 0xFF, (gw >> 8) & 0xFF, (gw >> 16) & 0xFF, gw >> 24, vpnIfNames[index]
    );
    if(index == INDEX_CLIENT)
      p += sprintf(p, "  \"%s\"", ((dns) ? dns : NullString));
    AddLastPartOfCmd(index, p);

    DBGLS(cmd);

    RunScript(cmd);
  }

  AddAsincCB(index);
  return r;
}

int SynhWait(int index)
{
  if(! (tap_waitbfr[index]) ) return 1;

  DWORD n = 0;
  if(WaitForSingleObject(vpnOverlapped[index].hEvent, 500) != WAIT_OBJECT_0 )
  {
    debug("*****TAP Write timeout %d %d", index, n);
  }
  tap_waitbfr[index] = 0;
  if(!GetOverlappedResult(tuntap_fds[index], &vpnOverlapped[index], (DWORD *) &n, 0) )
  {
    int err = GetLastError();
    debug("*****TAP Write error %d %d %d %s", index, n, err, strerror(err) );
    return 0;
  }

  return n;
}

int SynhWrite(int index, void *b, int n)
{
  DWORD nn;
  if(!vpnOverlapped[index].hEvent) {
    vpnOverlapped[index].hEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
  }
  SynhWait(index);
  memset(&vpnOverlapped[index], 0, offset( OVERLAPPED, hEvent) );
  ResetEvent(vpnOverlapped[index].hEvent);
  if(!WriteFile(tuntap_fds[index], b, n, (DWORD *)&nn, &vpnOverlapped[index]))
  {
    if(GetLastError() !=  ERROR_IO_PENDING)
    {
      int err = GetLastError();
      debug("TAP%u write error %d %s\r\n", index, err, strerror(err));
      return 0;
    }
    tap_waitbfr[index] = b;
  }
  return n;
}


#endif

#ifdef DEBUG_VERSION
void print_pkt(int index, uchar *pktl)
{
  iphdr *iph;
  if(IS_TAP(index))
  {
#define ppkt ((VPN_TAPPacket *) pktl)
#ifdef ARM
//     debug("%X:%08X%02X > %08X%02X: ", ppkt->eth.ether_type,
//           DWORD_PTR(ppkt->eth.ether_shost[0]) , WORD_PTR(ppkt->eth.ether_shost[4])
//           DWORD_PTR(ppkt->eth.ether_dhost[0]) , WORD_PTR(ppkt->eth.ether_dhost[4])
//          );

#else
    debug("%X:%llX > %llX: ", ppkt->eth.ether_type,
          DDWORD_PTR(ppkt->eth.ether_shost[0]) & 0xFFffffFFFF,
          DDWORD_PTR(ppkt->eth.ether_dhost[0]) & 0xFFffffFFFF
         );
#endif
    iph = &ppkt->ip4;
#undef ppkt
  }
  else
  {
    iph = &((VPN_TUNPacket *) pktl)->ip4;
  }
  debug("%u:%d ip%u (%X:%X) %X>%X\r\n", index, WORD_PTR(*pktl),
        iph->version,
        iph->protocol,
        iph->id,
        iph->saddr,
        iph->daddr
       );
}
#endif

void CloseVPNClient(int i)
{

  AddToLog(0, vpn_list[i]->s, & vpn_list[i]->sa_c46, FmtShortVPN, "Connection closed.", vpn_list[i]->Tin, vpn_list[i]->Tout, (GetTickCount() - vpn_list[i]->tmout) / 1000, vpn_list[i]->a_user ? vpn_list[i]->a_user->name : "" );

  maxVPNset.Clear(vpn_list[i]->s);
  //SecClose((OpenSSLConnection*) vpn_list[i]->Adv);
  //CloseSocket(vpn_list[i]->s);
  //vpn_list[i]->UpdateLimits();
  vpn_list[i]->Close();


  MyLock(vpn_mutex);
  free(vpn_list[i]);
  vpn_count --;
  if(i != vpn_count)
  {
    vpn_list[i] = vpn_list[vpn_count];
  }
  MyUnlock(vpn_mutex);
}

//////////////////////////////////////////////
int IsVPN_IP_Free(uint ip)
{
  int i;
  for(i = 0; i < vpn_count; i++)
    if(vpn_list[i]->ipv4 == ip) return 0;
  return 1;
}
///////////////////

int AddRandomLine(struct timeval &x_time, char *t)
{
  u32 rt;
  gettimeofday(&x_time, 0);
  int rnd = 1 + ((rt = x_time.tv_sec ^ x_time.tv_usec) & 0x7F);
  int l = sprintf(t, "Rnd: ");
  memset(t + l, 'a' + ((rt >> 12) & 0xF), rnd);
  l += rnd;
  l += sprintf(t + l, "\r\n\r\n");
  return l;
}

#ifndef VPNCLIENT_ONLY

u16 ip_checksum(u8* bfr, int len)
{
  u32 checksum = 0;
  u8 * end = bfr + len;

  /*  odd len add last byte and reset end */
  if(len & 1)
  {
    end = bfr + len - 1;
    checksum += (*end) << 8;
  }

  /*  add words of two len,one by one */
  while(bfr < end)
  {
    checksum += bfr[0] << 8;
    checksum += bfr[1];
    bfr += 2;
  }

  /*  add carry if any */
  u32 carray = checksum >> 16;
  while (carray)
  {
    checksum = (checksum & 0xffff) + carray;
    carray = checksum >> 16;
  }

  return (~checksum) & 0xffff;
}

int send_echo_request(u32 ip, int len)
{
  union {
    struct icmp_echo icmp;
    u8 bfr[600];
  };
  int n = 5;
  int r = 0;
  struct sockaddr_in addr;

  int s = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
  SetCloseExec(s);
  if (s == -1)
  {
    debug("Error get socket for welcom PING: %d %s\n", errno, strerror(errno));
    return -1;
  }

  memset(&addr, 0, sizeof(addr));

  /* fill address,set port to 0 */
  addr.sin_family = AF_INET;
  addr.sin_port = 0;
  addr.sin_addr.s_addr = ip;

  /* fill header files */
  memset(&icmp, 0, len);
  icmp.type = 8;
  icmp.code = 0;
  icmp.ident = 0x1234;
  icmp.seq = 1;

  /* calculate and fill checksum */
  icmp.checksum = htons(ip_checksum((unsigned char*)&icmp, len));

  while(n > 0)
  {
    /* send it */
    if( sendto(s, (char *) &icmp, len, 0,
               (struct sockaddr*)&addr, sizeof(addr)) != len )
    {
      if(errno == 105) {
        Sleep(1);
        n--;
        continue;
      }
      debug("Welcom ping sending error %d, %s\n", errno, strerror(errno));
      r = -1;
      break;
    }
    break;
  }
  Sleep(10);
  closesocket(s);
  return r;
}

int Req::InsertVPNclient()
{
  VPNclient *cl;
  int l;
  User *tuser = 0;
  char *t, *t1;
  char *p = 0;
  int isTap;
  ulong ip = 0;
  long long mac;
  int  reconnect = 0;
  uint id_ip = 0;
  VPNUserLimit *lmt = 0;
  struct timeval x_time;


  //DBGL("");

  if(vpn_count >= vpn_max)
  {
    debug("Too many VPN clients. Can't insert new\r\n");
    return -1;
  }
  //DBGL("");

  if( ( ! (s_flgs[3] & FL3_VPN_PUBLIC) )  && ! (tuser = ChUser(UserHTTP)) )
  {
// lbLogout:

    //DBGL("");

#ifdef WITHMD5
    SendDigestAuthReq(loc);
#else
    Send(AuthErr, strlen(AuthErr)  ) ;// sizeof(AuthErr)-1);
#endif
    return -1;
  }
  a_user = tuser;

  DBGL("");

  isTap = 0;
  if( (t =  GetVar(http_var, "tap") ) ) isTap++;
  else t =  GetVar(http_var, "tun");
  if( (!t) || tuntap_fds[isTap] == INVALID_HANDLE_VALUE )
  {
    HttpReturnError("Error. Selected VPN type disabled...");
    return -1;
  }

  if( s_flgs[3] & (FL3_VPN_ULIMIT | FL3_VPN_IPLIMIT) )
  {
    lmt = ((VPNclient *)this)->SetLimit();
    if(lmt->UpdateIn(Tin) || lmt->UpdateOut(Tout) )
    {
      HttpReturnError("Limit overflow...", 509);
      return -1;
    }
  }

  DBGLS(t);
  if( (t1 = GetVar(http_var, "reconnect")) )
  {
    id_ip = atouix(t1);
    for(int i = 0; i < vpn_count; i++)
    {
      if(id_ip == vpn_list[i]->ipv4)
      {
        if(tuser == vpn_list[i]->a_user)
        {
          cl = vpn_list[i];
          maxVPNset.Clear(cl->s);
          cl->Close();
          ip = cl->ipv4;
          reconnect++;
          debug("Reconnect...\r\n");
          goto lb_reconnect;
        }

        debug("Bad user for reconnect...\r\n");

        break;
      }
    }


    debug("Not found for reconnect %u.%u.%u.%u...\r\n", id_ip & 0xFF, (id_ip >> 8) & 0xFF, (id_ip >> 16) & 0xFF, id_ip >> 24);
    if(id_ip < vpn_first_remote_ip[isTap] || id_ip >= (vpn_first_remote_ip[isTap] + vpn_total_remote_ip[isTap]))
    {
      id_ip = 0;
    }
  }

//   cl = new VPNclient;
  cl = (VPNclient *) malloc(sizeof(VPNclient));
  if(!cl) return -1;
lb_reconnect:
  memcpy(cl, this, sizeof(Req));
  memcpy(&cl->tls, Adv, sizeof(OpenSSLConnection) );
  cl->Adv = &cl->tls;
  cl->tls.CallbackParam = cl;
  cl->a_user = tuser;
  SecUpdateCB(&cl->tls);
  cl->limits = lmt;

  cl->fl = F_VPNTUN << isTap;
  cl->tun_index = isTap;
  if(!reconnect)
  {
    ip = strtoul(t, &p, 16);
    if(id_ip) ip = id_ip;
    if( (!ip) || (vpn_total_remote_ip[isTap] && ! IsVPN_IP_Free(ip)) )
    {
      if(vpn_first_remote_ip[isTap] && vpn_total_remote_ip[isTap])
      {
        if(vpn_next_remote_ip[isTap] < vpn_first_remote_ip[isTap]) vpn_next_remote_ip[isTap] = vpn_first_remote_ip[isTap];
        ip = vpn_next_remote_ip[isTap];
        do {
          if(IsVPN_IP_Free(ip))
          {
            vpn_next_remote_ip[isTap] = ip;
            goto found_free_ip;
          }

#ifdef BIG_ENDIAN
          ip++;
          if( (ip - vpn_first_remote_ip[isTap]) >= vpn_total_remote_ip[isTap] ) ip = vpn_first_remote_ip[isTap];
#else
          ip = htonl(ip);
          ip++;
          if( (ip - htonl(vpn_first_remote_ip[isTap])) >= vpn_total_remote_ip[isTap] ) ip = vpn_first_remote_ip[isTap];
          else ip = htonl(ip);
#endif

        } while( ip != vpn_next_remote_ip[isTap] );
        ip = 0;
        debug("Not found free IP for %s\r\n", TUNTAPNames[isTap]);
found_free_ip:;
      }
    }
  }
  t = loc + 1024;
  l = sprintf(t, "HTTP/1.0 200\r\n");
  if(ip)
  {
    char *tt;
    uint msk;
    msk = ConvertIP(tt = tuntap_ipv4nmask[isTap]);
    l += sprintf(t + l, "ip: %X\r\n"
                 "mask: %X\r\n"
                 "gw: %X\r\n"
                 "mtu: %X\r\n"
                 , ip,
                 //vpn_nmask[isTap], //vpn_gw[isTap]
                 msk,
                 ConvertIP(tt = tuntap_ipv4[isTap]), vpn_mtu[isTap]
                );
    if(vpn_dns[isTap] && strchr(vpn_dns[isTap], '.') ) {
      l += sprintf(t + l, "dns: %s\r\n", vpn_dns[isTap]);
    }

#ifdef USE_IPV6
    if(vpn_first_remote_ip6[isTap].ui[0])
    {
      addr_v6_t  *first6 = vpn_first_remote_ip6 + isTap;
      addr_v6_t  *gw6 = tuntap_ipv6a + isTap;
      addr_v6_t  *ip6 = cl->ipv6 + 1;

      int d = htonl(ip) - htonl(vpn_first_remote_ip[isTap]);


      ip6->ull[0] = first6->ull[0];
      ip6->ui[2] = first6->ui[2];
      ip6->ui[3] = htonl( htonl(first6->ui[3]) + d);
      l += sprintf(t + l, "ipv6: %X %X %X %X %X\r\n",
                   ip6->ui[0],
                   ip6->ui[1],
                   ip6->ui[2],
                   ip6->ui[3],
                   tuntap_ipv6plen[isTap]
      );

      cl->fl |= F_VPN_IP6SET2;
      if(gw6->ui[0])
      {
        l += sprintf(t + l, "gw6: %X %X %X %X\r\n",
                     gw6->ui[0],
                     gw6->ui[1],
                     gw6->ui[2],
                     gw6->ui[3]
        );
      }

    }
#endif
    cl->ipv4 = ip;
    cl->ipv4bcast = ip | ~msk; // ~vpn_nmask[isTap];
    cl->fl |= F_VPN_IPSET;
  }

  if(lmt &&  (s_flgs[3] & FL3_VPN_SEND_LIMIT))
  {
    l += sprintf(t + l, "Limits:");

    for(int i = 0; i < 3; i++)
      l += sprintf(t + l, " %X %X %X",
                   (uint)((lmt->lim[i].in_bytes - lmt->in +  0x7ffffll) >> 20),
                   (uint)((lmt->lim[i].out_bytes - lmt->out + 0x7ffffll) >> 20),
                   lmt->lim[i].end);

    l += sprintf(t + l, "\r\n");
  }

  l += AddRandomLine(x_time, t + l);
  //l += sprintf(bfr + l, "\r\n");

  cl->Send(t, l);
  DBGLA("send: |%s|", t)
  if(p && (mac = strtoll(SkipSpace(p), 0, 16)) )
  {
    cl->macl = mac;
    //! cl->fl |= F_VPN_MACSET;
    DBGLA("set mac %s %X-%X", p, cl->mac[0], cl->mac[1]);
  }

  DBGL("Ok");
  cl->pos_pkt = 0;


  if(! reconnect) vpn_list[vpn_count++] = cl;
  maxVPNset.Set(s);
  SetKeepAliveSock(s);

  fl = F_KEEP_ALIVE | F_VPNANY;
  s = -1;
  Adv = 0;

  AddToLog(0, cl->s, & cl->sa_c46, ">>VPN Connection open %s %s %u.%u.%u.%u\r\n", cl->a_user ? cl->a_user->name : "",
           TUNTAPNames[isTap], ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, ip >> 24); // TODO: Big endian fix

  if(vpn_limit_fname && next_save_limits < x_time.tv_sec)
    VPNSaveLimit();

  /* Send welcome ping: */
  Sleep(100);
  send_echo_request(ip, 48 + ((x_time.tv_usec ^ ip) & 0x1FF));

  return 0;
}


void UpdateIPv6(int i)
{
  char *t = IPv6Addr(tuntap_ipv6a[i].us, tuntap_ipv6[i]);

  if(tuntap_ipv6a[i].ui)
  {
    if(t && *t == '/')
    {
      tuntap_ipv6plen[i] = atoui(t + 1);
    }
    else tuntap_ipv6plen[i] = 64;
  }
}

int onVPNIPv6Update(CfgParam *th)
{
  int i = (long) th->vv;

  UpdateIPv6(i);

  return 1;
}

#endif //VPNCLIENT_ONLY


int VPNclient::RecvPkt()
{
  int l, ll;
  int lin;
  //HANDLE h;
//  DBGLA("recv %d", pos_pkt);
#ifdef VPN_WIN
  if( tap_waitbfr[tun_index] == (pkt + 2) ) SynhWait(tun_index);
#endif

  if(MAX_MTU > (uint)pos_pkt)
  {
    fl |= F_JUSTPOOL;
    l = Recv(pkt + pos_pkt, MAX_MTU - pos_pkt);
    if(l <= 0) return -1;
    pos_pkt += l;
    if(pos_pkt < 2) return 0;
  }
//  DBGLA("l=%d pos=%d pkt_len=%d",l, pos_pkt, pkt_len);

  if(pkt_len >= MAX_MTU ||
      (pkt_len < ( (fl & F_VPNTAP) ? sizeof(ether_header) : sizeof(iphdr) ) )
      || ((uint)pos_pkt) > MAX_MTU )
  {
    debug("VPN synchronization error %d %d\r\n", pos_pkt, pkt_len );
    pos_pkt = 0;
    if(fl & F_VPN_LASTSINHERROR) return -1;
    fl |= F_VPN_LASTSINHERROR;
  }
  fl &= ~F_VPN_LASTSINHERROR;
  lin = 0;
  while(pos_pkt > 2 && (uint)pos_pkt >= (ll = pkt_len + 2))
  {

#ifndef VPNCLIENT_ONLY
    if ( (fl & F_VPNTAP) &&
         tun_index != INDEX_CLIENT &&
         vpn_mac[tun_index] &&
         (! (tappkt.eth.ether_dhost[0] & 1)) &&
         (
           (
             (tappkt.eth.ether_type == ETHERTYPE_IP_LE)  &&
             tappkt.ip4.daddr == tuntap_ipv4a[INDEX_TAP]
           ) ||
           (tappkt.eth.ether_type == ETHERTYPE_ARP_LE)  &&
           tappkt.arp.tip == tuntap_ipv4a[INDEX_TAP]
         )
       )
    {
      if(s_flgs[3] & FL3_VPN_UPDMAC)
        memcpy(tappkt.eth.ether_dhost, vpn_mac + tun_index, 6);
      else if(memcmp(tappkt.eth.ether_dhost, vpn_mac + tun_index, 6))
      {
        time_t lpt = time(0);
        if(KeepAliveExpired < lpt) {
          debug("packet for unknown MAC: %X%02X != %X %llX", DWORD_PTR(tappkt.eth.ether_dhost[0]),
                WORD_PTR(tappkt.eth.ether_dhost[4]), DWORD_PTR(vpn_mac[tun_index]), vpn_mac[tun_index]);
          send_echo_request(ipv4, 48);
          KeepAliveExpired = lpt + 20;
        }
      }
    }
#endif

#ifdef VPN_WIN
    l = SynhWrite(tun_index, pkt + 2, pkt_len);
#else
    l = write(tuntap_fds[tun_index], pkt + 2, pkt_len);
#endif
    //DBGLA("tun_proto = %X l=%d", tunpkt.tun_proto, l )
    if(l != pkt_len)
    {
      debug("TUN(%d,%X) write %d error %d %d %s\r\n", tun_index, (fl & F_VPNTAP), pkt_len, l, errno, strerror(errno));
      pos_pkt = 0;
      return 0; // -1;
    }
    lin += pkt_len + 2;

    if(fl & F_VPNTUN)
    {
      if( (! (fl & F_VPN_IPSET) ) &&
#ifdef USE_TUN_PI
          tunpkt.tun_proto == ETHERTYPE_IP_LE &&
#else
          (tunpkt.ip4.version) == 4 &&
#endif
          tunpkt.ip4.saddr)
      {
        ipv4 = tunpkt.ip4.saddr;
        fl |= F_VPN_IPSET;
        DBGLA("Set IP: %X", tunpkt.ip4.saddr)
      }
      if( (! (fl & F_VPN_IP6SET) ) &&
#ifdef USE_TUN_PI
          tunpkt.tun_proto == ETHERTYPE_IPV6_LE &&
#else
          (tunpkt.ip4.version) == 6 &&
#endif
          WORD_PTR(tunpkt.ip6.ip6_src.s6_addr[0]) == 0xfe80 )
      {
        DBGL("")

        memcpy(& ipv6[0], tappkt.ip6.ip6_src.s6_addr, sizeof(ipv6[0]) );
        fl |= F_VPN_IP6SET;
      }
      if( (! (fl & F_VPN_IP6SET2) ) &&
#ifdef USE_TUN_PI
          tunpkt.tun_proto == ETHERTYPE_IPV6_LE &&
#else
          (tunpkt.ip4.version) == 6 &&
#endif
          WORD_PTR(tunpkt.ip6.ip6_src.s6_addr[0]) < 0xfe00 &&
          WORD_PTR(tunpkt.ip6.ip6_src.s6_addr[0]) & ~0x40  )
      {

        DBGL("")

        memcpy(& ipv6[1], tappkt.ip6.ip6_src.s6_addr, sizeof(ipv6[0]) );
        fl |= F_VPN_IP6SET2;
      }
    }
    else if(fl & F_VPNTAP)
    {
      //DBGLA("tap proto = %X", tappkt.eth.ether_type)

      if( //tappkt.eth.ether_type == ETHERTYPE_ARP_LE  ||
        (! (fl & F_VPN_MACSET) ) && ! (tappkt.eth.ether_shost[0] & 1) )
      {
        mac[1] = 0;
        memcpy(&macb, &tappkt.eth.ether_shost, 6);
        //macl = DDWORD_PTR(tappkt.eth.ether_shost[0]) & 0xFFFFffffFFLL;
        fl |= F_VPN_MACSET;
        DBGLA("client mac=%X-%X", mac[0], mac[1])
      }

      if(! (fl & F_VPN_IPSET) )
      {
        if(tappkt.eth.ether_type == ETHERTYPE_IP_LE) {
          if(tappkt.ip4.saddr)
          {
            ipv4 = tunpkt.ip4.saddr;
            fl |= F_VPN_IPSET;
            DBGLA("ip=%X", ipv4)
          }
        }
        /*
            else if(tappkt.eth.ether_type == ETHERTYPE_ARP_LE) {
              if(tappkt.arp.op == ARPOP_REQUEST && tappkt.arp.sip)
              {
                ipv4 = tappkt.arp.sip;
                fl |= F_VPN_IPSET;
                DBGLA("ARP ip=%X",ipv4)
              }
            }
           */
      }
      if( (! (fl & F_VPN_IP6SET) ) && tappkt.eth.ether_type == ETHERTYPE_IPV6 && WORD_PTR(tappkt.ip6.ip6_src.s6_addr[0]) ==
#ifdef BIG_ENDIAN
          0xFE80
#else
          0x80fe // LE machine!!!
#endif
        )
      {
        memcpy(& ipv6[0], tappkt.ip6.ip6_src.s6_addr, sizeof(ipv6[0]) );
        fl |= F_VPN_IP6SET;
      }
      if( (! (fl & F_VPN_IP6SET2) ) && tappkt.eth.ether_type == ETHERTYPE_IPV6 &&
          tappkt.ip6.ip6_src.s6_addr[0] < 0xfe &&
          WORD_PTR(tappkt.ip6.ip6_src.s6_addr[0]) &
#ifdef BIG_ENDIAN
          ~0x40
#else
          ~0x4000
#endif
        )
      {
        memcpy(& ipv6[1], tappkt.ip6.ip6_src.s6_addr, sizeof(ipv6[0]) );
        fl |= F_VPN_IP6SET2;
      }
    }

    if((uint)pos_pkt > (uint)ll)
    {
      pos_pkt -= ll;
      memcpy(pkt, pkt + ll, pos_pkt);
    }
    else pos_pkt = 0;
    VPNreceved += l;
    VPNreceved_pkt ++;

  }
#ifndef VPNCLIENT_ONLY
  if(limits && limits->UpdateIn(lin) )  return 0;
#endif //VPNCLIENT_ONLY
  return 1;
}

int ReInitTUNTAP(char *reason, int i)
{
  debug("VPN Error %s for %s %d %d %s\r\n", reason, TUNTAPNames[i], errno, strerror(errno));
  CancelIo(tuntap_fds[i]);
  close(tuntap_fds[i]);
  tun_alloc(i);
  if(i == INDEX_CLIENT && vpn_cln_connected) tun_up(i, vpn_cln_connected->ipv4, client_nmask, vpn_cln_connected->ipv4gw, client_dns);
  return (int) tuntap_fds[i];
}

void OnPktFromIf(uchar *pkt, int i)
{
  int r, l, k;
// DBGLA("%u read %u %u",TUNTAPNames[i], pkt_len,vpn_count);
  l = 0;
  for(k = 0; k < vpn_count; k++)
  {
    r = vpn_list[k]->SendIsUs(pkt, i);
    if( r < 0 ) {
      DBGLA("Send error %d", r)
      CloseVPNClient(k);
    }
    else if(r > 0)
    {
      l++;
      if(r == PKT_US) break;
    }
  }
  if(!l)
  {
#ifdef DEBUG_VERSION
    DBGL("DROPED")
    print_pkt(i, pkt);
#endif
    VPNdroped ++;  //TODO: bytes stat
  }
  else {
    VPNsendet += l;
    VPNsendet_pkt ++;
  }
}

#ifndef VPNCLIENT_ONLY

ulong WINAPI VPN_Thread(void *)
{
  fd_set set;
  fd_set er_set;
  timeval  TVal;
  int    i, j;
  union {
    short pkt_len;
    uchar pkt[MAX_MTU + 4];
  };

  while(is_no_exit)
  {
#ifdef VPN_WIN
    if(!vpn_count)
    {
      Sleep(500);
      continue;
    }
#endif
    memcpy(&set, &VPNset, sizeof(set) );
    memcpy(&er_set, &set, sizeof(er_set));
    TVal.tv_sec = 1;
    TVal.tv_usec = vpn_rescan_us;
    j = select(vpn_max_fd + 1, &set, 0, &er_set, &TVal);
    if(j > 0)
    {

      // DBGL("");
#ifndef VPN_WIN

      for(i = 0; i < 2; i++)
        if(tuntap_fds[i] > 0 && FD_ISSET(tuntap_fds[i], &set) )
        {
          if( (pkt_len = read(tuntap_fds[i], pkt + 2, MAX_MTU)) <= 0 )
          {
            ReInitTUNTAP("read", i);
          }
          else
          {
            OnPktFromIf(pkt, i);
          }
          j--;
        }
        else  if( FD_ISSET(tuntap_fds[i], &er_set) )
        {
          ReInitTUNTAP("set", i);
          j--;
        }
#endif
      for(i = 0; i < vpn_count && j > 0; i++)
        if( FD_ISSET(vpn_list[i]->s, &set) )
        {
          if(vpn_list[i]->RecvPkt() < 0 )
          {
            DBGLA("Recv error %d", j)
            CloseVPNClient(i);
          }
          j--;
        }
        else if( FD_ISSET(vpn_list[i]->s, &er_set) )
        {
          DBGLA("Socket error %d", j)
          CloseVPNClient(i);
          j--;
        }
    }
  }

  VPN_Done();
  return 0;
}
#endif

void  CloseTunTap()
{
  for(int i = 0; i < 3; i++)
    if(tuntap_fds[i] >= 0) {
      CancelIo(tuntap_fds[i]);
      close(tuntap_fds[i]);
      tuntap_fds[i] = INVALID_HANDLE_VALUE;
    }
}

#ifndef VPNCLIENT_ONLY

int VPN_Init()
{
  int  i;
  char *t;
  for(i = 0; i < 2; i++)
  {
    if(vpn_first_remote_ipc[i] && vpn_first_remote_ipc[i][0])
      vpn_next_remote_ip[i] = vpn_first_remote_ip[i] = ConvertIP(t = vpn_first_remote_ipc[i]);

    if(vpn_first_remote_ip6c[i] && vpn_first_remote_ip6c[i][0])
      IPv6Addr(vpn_first_remote_ip6[i].us, vpn_first_remote_ip6c[i]);

    /*
       if(vpn_gwc[i] && vpn_gwc[i][0])
         vpn_gw[i] = ConvertIP(t=vpn_gwc[i]);
    */
    //if(tuntap_ipv4nmask[i] && tuntap_ipv4nmask[i][0])
    //  vpn_nmask[i] = ConvertIP(t=tuntap_ipv4nmask[i]);
  }


  if(USE_TUN) tun_alloc(0);
  if(USE_TAP) tun_alloc(1);
  if(tun_fd == INVALID_HANDLE_VALUE && tap_fd == INVALID_HANDLE_VALUE) return -1;

  vpn_list = (VPNclient **) malloc( sizeof(VPNclient *) * (vpn_max + 1) );
  if(!vpn_list) {
    CloseTunTap();
    return -1;
  }
  VPNLoadLimit();
  next_save_limits = time(0) + save_limits_interval;

  return (int) CreateThread(&secat, 0x5000 + MAX_MTU, (TskSrv)VPN_Thread, (void *)0, 0, &trd_id);
}

#endif //VPNCLIENT_ONLY

int VPNclient::SendIsUs(uchar *pktl, int tuntap)
{
  int ret = PKT_NOT_US;
  int r;

  if(!tuntap)
  { // TUN
    //  DBGLA("tun %u %X %X", tun_index,fl,fl & F_VPNTUN )
    if(fl & F_VPNTUN)
    {
#define ppkt ((VPN_TUNPacket *) pktl)
#ifdef USE_TUN_PI
      proto = ppkt->tun_proto;
      DBGLA("tun ppkt: %X", ppkt->tun_proto);
      switch(ppkt->tun_proto)
#else
      switch(ppkt->ip4.version)
#endif
      {
#ifdef USE_TUN_PI
        case ETHERTYPE_IP_LE:
#else
        case 4:
#endif
          //DBGLA("IP: %X %X",ppkt->ip4.daddr, ipv4)

          if(ppkt->ip4.daddr == ipv4) ret = PKT_US;
          else if( (ppkt->ip4.daddr & MCAST_MASK) == MCAST_DETECT ||
                   ppkt->ip4.daddr == ipv4bcast ||
                   ppkt->ip4.daddr == BROADCAST_ANY
                 ) ret = PKT_BCAST;
          else  break;
          if(0) {
#ifdef USE_TUN_PI
          case ETHERTYPE_IPV6_LE:
#else
          case 6:
#endif
            if(
              (!memcmp( & ppkt->ip6.ip6_dst, &ipv6[0], sizeof(ppkt->ip6.ip6_dst) ) ) ||
              (!memcmp( & ppkt->ip6.ip6_dst, &ipv6[1], sizeof(ppkt->ip6.ip6_dst) ) )
            ) ret = PKT_US;
            else if(
#if __BYTE_ORDER__  !=  __ORDER_LITTLE_ENDIAN__
              WORD_PTR(ppkt->ip6.ip6_dst.s6_addr[0]) == 0xFF02  // Multicast
#else
              WORD_PTR(ppkt->ip6.ip6_dst.s6_addr[0]) == 0x20FF  // Multicast
#endif
            ) ret = PKT_BCAST;
            else  break;
          }
          if( (r = Send(pktl, ppkt->len + 2)) <= 0) ret = -1;
#ifndef VPNCLIENT_ONLY
          else if(limits && limits->UpdateOut(r) ) ret = -1;
#endif //VPNCLIENT_ONLY
          break;
        default:

          DBGLA("Unknow tun ppkt: %X", DWORD_PTR(ppkt->ip4) );

      }
#undef  ppkt
    }
    // TODO: else Tun/Tap gate
  }
  else
  { //TAP
    if(fl & F_VPNTAP)
    {
#define ppkt ((VPN_TAPPacket *) pktl)
//       DBGLA("tap ppkt: %X %08X%04X %08X%04X  mcst:%X", ppkt->eth.ether_type,
//             DWORD_PTR(ppkt->eth.ether_dhost[0]), WORD_PTR(ppkt->eth.ether_dhost[4]) ,
//             mac[0], mac[1],  ppkt->eth.ether_dhost[0] & 0x1);

//      DBGLA("tap ppkt: %X %llX %llX mcst:%u", ppkt->eth.ether_type, DDWORD_PTR(ppkt->eth.ether_dhost[0]) & 0xFFffffFFFF, macl & 0xFFffffFFFF,   ppkt->eth.ether_dhost[0] & 0x1   );
      if(
#ifdef OPT64
        macl == (DDWORD_PTR(ppkt->eth.ether_dhost[0]) & 0xFFFFffffFFLL)
#else
        ( !memcmp(ppkt->eth.ether_dhost, &macb, 6) )
#endif
      ) ret = PKT_US;
      else if(
        //(!memcmp(ppkt->ether_dhost, &NullLongLong, 6) ) ||
        ppkt->eth.ether_dhost[0] & 0x1   // multicast
      )  ret = PKT_BCAST;
      else
      {
        DBGLA("tap ppkt: %X %08X-%04X != %08X-%04X  mcst:%X", ppkt->eth.ether_type,
              DWORD_PTR(ppkt->eth.ether_dhost[0]), WORD_PTR(ppkt->eth.ether_dhost[4]),
              mac[0], mac[1],  ppkt->eth.ether_dhost[0] & 0x1);
        if(ppkt->eth.ether_type != ETHERTYPE_ARP_LE || (fl & F_VPN_MACSET))
          return ret;
      }
      if((r = Send(pktl, ppkt->len + 2)) <= 0) ret = -1;
#ifndef VPNCLIENT_ONLY
      else if(limits && limits->UpdateOut(r) ) ret = -1;
#endif //VPNCLIENT_ONLY

#undef  ppkt
    }
    // TODO: else Tun <=> Tap gate
  }
  return ret;
}


void VPN_Done()
{
  int i;

#ifndef VPNCLIENT_ONLY
  VPNSaveLimit();
#endif //VPNCLIENT_ONLY
  MyLock(vpn_mutex);
  if(vpn_list) {
    for(i = 0; i < vpn_count; i++)
    {
      CloseSocket(vpn_list[i]->s);
    }
    vpn_count = 0;
  }

  CloseTunTap();
  if(vpn_list) {
    free(vpn_list);
    vpn_list = 0;
  }
  MyUnlock(vpn_mutex);
}

#ifndef VPNCLIENT_ONLY

uint limitPeriods[] = {3600, 86400, 86400 * 30};
uint VPNInLimitMb[3];
uint VPNOutLimitMb[3];
u64 VPNInLimit[3];
u64 VPNOutLimit[3];

void VPNUserLimit::UpdateFast()
{
  time_t current;
  u64 li;
  u64 lo;
  int i;
  limitPerTime *lpt;

  in_fast = (u64) - 1;
  out_fast = (u64) - 1;
  current = time(0);
  for(i = 0; i < 3; i++)
  {
    lpt = lim + i;
    if(current > lpt->end)
    {
      lpt->end = current + limitPeriods[i];
      //debug("Init end%u %X\r\n",i, lpt->end);
      lpt->in_bytes = in + VPNInLimit[i];
      lpt->out_bytes = out + VPNOutLimit[i];
    }

    if(VPNInLimit[i]) {
      li = lpt->in_bytes;
      if(in_fast > li) in_fast = li;
    }
    if(VPNOutLimit[i]) {
      lo = lpt->out_bytes;
      if(out_fast > lo) out_fast = lo;
    }
  }
}

int VPNUserLimit::UpdateIn(uint l)
{

  if( (in += l) < in_fast) return 0;
  UpdateFast();
  if(in < in_fast) return 0;
  return -1;
}

int VPNUserLimit::UpdateOut(uint l)
{

  if( (out += l) < out_fast) return 0;
  UpdateFast();
  if(out < out_fast) return 0;
  return -1;
}

shs_mutex_t vpn_limit_mutex = SHS_MUTEX_INITIALIZER;

void ClearLimits(uint end, uint pp)
{
  VPNUserLimit* p;
  MyLock(vpn_limit_mutex);
  for(p = vpn_limits; p; p = p->next)
  {
    if( p->lim[2].end == end && pp == (uint)(long)p )
    {
      p->lim[0].end = 0;
      p->lim[1].end = 0;
      p->lim[2].end = 0;
      p->UpdateFast();
      break;
    }
  }
  MyUnlock(vpn_limit_mutex);

}

VPNUserLimit *VPNclient::SetLimit()
{
  VPNUserLimit* p;
  MyLock(vpn_limit_mutex);
  for(p = vpn_limits; p; p = p->next)
  {
    if( (s_flgs[3] & FL3_VPN_ULIMIT) && a_user == p->usr ) break;
    if( (s_flgs[3] & FL3_VPN_IPLIMIT) && CmpIP(&p->sa_c46, &sa_c46) ) break;
  }
  if(!p) {
    p = (VPNUserLimit *) Malloc(sizeof(VPNUserLimit));
    if(p) {
      p->usr = a_user;
      memcpy(&p->sa_c46, &sa_c46, sizeof(p->sa_c46));
      p->next = vpn_limits;
      vpn_limits = p;
    }
  }
  MyUnlock(vpn_limit_mutex);
  return p;
}

inline uint B2Mb(u64 b)
{
  return (b + 0x7FFFFF) >> 20;
}

void VPNSaveLimit()
{
  char bfr[0x2000];
  char *pb = bfr;
  VPNUserLimit *p;
  int i;
  int h;


  if((!vpn_limit_fname) || !vpn_limits)
    return;

  if( (h = _lcreat(vpn_limit_fname, 0)) < 0 )
  {
    debug("Can't create file %s %d %s\r\n", vpn_limit_fname, errno, strerror(errno));
  }
  else
  {

    for(p = vpn_limits; p; p = p->next)
    {
      if(p->usr)
        pb += sprintf(pb, "u;%s", p->usr->name);
      else
      {
        *pb++ = 'i';
        *pb++ = ';';
        pb += IP2S(pb, &p->sa_c);
      }

      pb += sprintf(pb, ";%llu;%llu;%llu;%llu",
                    p->in,
                    p->out,
                    p->in_fast,
                    p->out_fast
                   );

      for(i = 0; i < 3; i++)
      {
        pb += sprintf(pb, ";%llu;%llu;%llu",
                      (u64) p->lim[i].end,
                      p->lim[i].in_bytes,
                      p->lim[i].out_bytes);
      }

      *pb++ = '\n';

      if( (i = pb - bfr) > 0x1000)
      {
        _hwrite(h, bfr, i);
        pb = bfr;
      }
    }

    if( (i = pb - bfr) )
      _hwrite(h, bfr, i);
    _lclose(h);
  }

  next_save_limits = time(0) + save_limits_interval;
}


const u8 SaveLimFields[] = {
  offset(VPNUserLimit, in),
  offset(VPNUserLimit, out),
  offset(VPNUserLimit, in_fast),
  offset(VPNUserLimit, out_fast),
  offset(VPNUserLimit, lim[0].end),
  offset(VPNUserLimit, lim[0].in_bytes),
  offset(VPNUserLimit, lim[0].out_bytes),
  offset(VPNUserLimit, lim[1].end),
  offset(VPNUserLimit, lim[1].in_bytes),
  offset(VPNUserLimit, lim[1].out_bytes),
  offset(VPNUserLimit, lim[2].end),
  offset(VPNUserLimit, lim[2].in_bytes),
  offset(VPNUserLimit, lim[2].out_bytes)
};

#define TOTAL_LIM_FIELDS  (sizeof(SaveLimFields) + 2 )

void VPNLoadLimit()
{
  int h;
  int l, i;
  char *bfr;
  char *bp;
  char *e;
  union {
    VPNUserLimit *p;
    u8 * pc;
  };
  User *u;
  char *ar[TOTAL_LIM_FIELDS + 2];
  int n;

  if(!vpn_limit_fname)
    return;

  if( (h = _lopen(vpn_limit_fname, 0)) < 0 )
  {
    debug("Can't open file %s %d %s\r\n", vpn_limit_fname, errno, strerror(errno));
    return ;
  }

  l = FileSize(h);
  bfr = (char *) Malloc(l + 0x20);
  if(!bfr)
    return;

  bp = bfr;
  _hread(h, bfr, l);

  while ( (e = strchr(bp, '\n')) )
  {
    *e++ = 0;

    if( (n = split(bp, ";", ar, TOTAL_LIM_FIELDS + 1)) >= TOTAL_LIM_FIELDS)
    {
      DBGLA("Total %u field %s %s", n, ar[0], ar[1])
      if(*bp == 'u')
      {
        u = FindUser(ar[1], UserHTTP, 0, 0);
        if(!u)
          goto cont;
      }
      p = (VPNUserLimit *) Malloc(sizeof(VPNUserLimit));
      if(!p)
        break;

      if(*bp == 'u')
        p->usr = u;
      else
      {
        if(strchr(ar[1], ':'))
        {
          IPv6Addr((ushort *)& p->sa_c6.sin6_addr, ar[1]);
          p->sa_c.sin_family = AF_INET6;
        }
        else
        {
          p->sa_c.sin_addr.s_addr = ConvertIP(ar[1]);
          p->sa_c.sin_family = AF_INET;
        }
      }

      for(i = 0; i < sizeof(SaveLimFields); i++)
        *(u64 *) (pc + SaveLimFields[i]) = atoll(ar[i + 2]);

      p->next = vpn_limits;
      vpn_limits = p;

      DBGLA("Readed saved limit for %s", ar[1])

    }
#ifdef DEBUG_VERSION
    else {
      DBGLA("To small records %d < %u", n, TOTAL_LIM_FIELDS);
    }
#endif
cont:
    bp = e;
  }

  free(bfr);
}

#endif // VPNCLIENT_ONLY

/*
void VPNclient::UpdateLimits()
{
  limitPerTime *lpt;
  if(!limits) return;
  for(int i=0; i<3; i++)
  {
    lpt = limits->lim + i;
    lpt->out_bytes -= Tout;
    lpt->in_bytes -= Tin;
  }
};
*/

#if 0
void addRoute(uint dstip, uint dstmsk, uint gw)
{
  //int rt_fd = socket( PF_INET, SOCK_DGRAM,  IPPROTO_IP);
  if(rt_fd <= 0) rt_fd = socket( PF_INET, SOCK_DGRAM,  IPPROTO_IP);

  struct rtentry route;
  memset( &route, 0, sizeof( route ) );

  ((struct sockaddr_in*) &route.rt_gateway)->sin_family = AF_INET;
  ((struct sockaddr_in*) &route.rt_gateway)->sin_addr.s_addr = gw;

  ((struct sockaddr_in*) &route.rt_dst)->sin_family = AF_INET;
  ((struct sockaddr_in*) &route.rt_dst)->sin_addr.s_addr = dstip;

  ((struct sockaddr_in*) &route.rt_genmask)->sin_family = AF_INET;
  ((struct sockaddr_in*) &route.rt_genmask)->sin_addr.s_addr = dstmsk;
  route.rt_flags = RTF_UP | RTF_GATEWAY;

  route.rt_metric = 0;

  if (ioctl( rt_fd, SIOCADDRT, &route ) < 0)
  {
    debug("ioctl failed and returned errno %s \n", strerror(errno));
  }
  //close( fd );
}


uint GetDefaultRoute()
{
#ifdef VPN_LINUX
  uint ret = 0;
  int fd, l, nlines, n, i, g;
  char *bfr;
  char *lines[32];
  char *words[16];
  enum {Iface = 0,   Destination,     Gateway,         Flags,   RefCnt,  Use,     Metric,  Mask,            MTU,     Window,  IRTT };
#define MAX_ROUTE_SIZE 0x10000
  bfr = (char *)malloc(MAX_ROUTE_SIZE);
  fd = open("/proc/net/route", O_RDONLY);
  if(fd > 0)
  {
    l = read(fd, bfr, MAX_ROUTE_SIZE - 1);
    close(fd);
    if(l > 0)
    {
      bfr[l] = 0;
      nlines = split(bfr, "\r\n", lines, 31);
      for(i = 1; i < nlines; i++)
      {
        n = split(lines[i], " \t", words, 15);
        if(n >= Mask)
        {
          if( (!atouix(words[Destination])) && (!atouix(words[Mask])) && (g = atouix(words[Mask])) && words[Destination][0] == '0' )
          {
            ret = g;
            goto ex_ret;
          }
        }
      }
    }
  }
ex_ret:
  free(bfr);
  return ret;
#else
  //TODO
#endif
}
#endif

int split(char *src, char *separators, char **result, int max_result)
{
  int ret = 0;
  while(*src && ret < max_result)
  {
    if(result)
    {
      *result = src;
      result++;
    }
    ret++;
    //while( ! strchr(separators, *src ) ) { if(!*src) goto ex2loop; src++ ; }
    if( (!(src = strpbrk(src, separators)) ) || ! *src )
      break;
    *src++ = 0;
    while( strchr(separators, *src ) ) { if(!*src) goto ex2loop; src++ ; }
  }
ex2loop:
  return ret;
}

#ifdef WITHMD5

int FindCopyVar(char *s, char *name, char *t, int l)
{
  char *v = PrFinVar(s, name);
  char *e;
  int ll;
  if(!v) return 0;
  e = strpbrk(v, "\t\r\n \",");
  if(!e) return 0;
  ll = e - v;
  if(l <= ll) ll = l - 1;
  memcpy(t, v, ll);
  t[ll] = 0;
  return 1;
};

void ChkEmpty(char *p)
{
  if(! *p )
    sprintf(p, "%X", Rnd() );
}
#endif

char *GetV6Addr(char *t, addr_v6_t *ip6)
{
  int i;
  for(i = 0; i<4; i++)
  {
    if(!t) break;
    t = SkipSpace(t);
    ip6->ui[i] = strtoul(t, &t, 16);
  }

  return t;
}

int VPNclient::ClientConnect(OpenSSLConnection *x)
{
  char bfr[2048];
  int  r;
  char *t;
  uint n, i;
  int  l;
// struct ifreq  ifr;
  char *dgtvars[10];
  uint HA1[6];
  char HA2Hex[40];
  int  tryes = 0;
  static int AuthBasic;
  struct timeval x_time;

  vpn_cln_connected = 0;
  if(!vpn_remote_host) return -5;
#ifndef  TLSWODLL
  if( (!PSecConnect) || PSecConnect == SecConnectAbcent)
  {

    debug( (PSecAccept) ? "Your version of 'libsec' library doesn't support functions required for VPN client. Please update it...\r\n"
           : "TLS/SSL library not loaded"
         );
    return -4;
  }
#endif
  timout = 60;
// DBGL("")

agayn1:
  s = call_socket(vpn_remote_host, vpn_client_port);
  if(s <= 0)
  {
    debug("VPN client: Can't connect to %s...\r\n", vpn_remote_host);
    return -1;
  }

// DBGL("")

  i = tbtAnon;
  if(s_flgs[3] & FL3_VPN_CHKTLS    ) i |= tbtVerfyRequired;
  if(s_flgs[3] & FL3_VPN_TLSIGNTIME) i |= tbtDontVerfyTyme;
  if(s_flgs[3] & FL3_VPN_TLSSSIGN  ) i |= tbtDontVerfySigner;
  if(s_flgs[3] & FL3_VPN_TLSSHSTYLE) i |= tbtSSHstyleVerfy;

  if(! TLSBegin(x, i, (s_flgs[3] & FL3_VPN_CHKTLS) ? vpn_remote_host : 0 ) )
  {
    debug("VPN client: Can't setup TLS to %s...\r\n", vpn_remote_host);
    CloseSocket(s);
    return -1;
  }

  DBGL("TLS OK!")
  l = 1024;

#ifdef WITHMD5
  if(!AuthBasic)
  {
    l += sprintf(bfr + l, "Digest ");
    memset(dgtvars, 0, sizeof(dgtvars));
    dgtvars[digtVar_username] = vpn_user;
    dgtvars[digtVar_nonce   ] = vpn_notice;
    dgtvars[digtVar_uri     ] = vpncln_name;
    dgtvars[digtVar_opaque  ] = vpn_opaque;
    ChkEmpty(vpn_notice);
    ChkEmpty(vpn_opaque);

    //dgtvars[digtVar_qop] = 0;

    //CalkHA1(vpn_user, vpn_passw, (uchar *)HA1);
    ConvPwdMD5L4(HA1, vpn_user, vpn_passw, vpn_realm);
    CalkPwdMD5D(dgtvars, HA1, "GET", HA2Hex);
    dgtvars[digtVar_response] = HA2Hex;
    for(i = 0; digetvars[i]; i++) if(dgtvars[i])
        l += sprintf(bfr + l, "%c%s=\"%s\"", (i) ? ',' : ' ', digetvars[i], dgtvars[i]);
    /*
     * l=sprintf(bfr+1024,"%X", r);
     * GenAPOP_dgst(vpn_passw, bfr+1124,bfr+1024,l);
     */
  }
  else
#endif
  {
    l += sprintf(bfr + l, "Basic ");
    l = Encode64(bfr + l, bfr + 1400, sprintf(bfr + 1400, "%s:%s", vpn_user, vpn_passw ) ) - bfr;
  }

  l = msprintf(bfr, "GET %s HTTP/1.1\r\n"
               "Authorization: %s\r\n"
               "Host: %s\r\n"
               "%s: %X %llX\r\n"
               "Connection: keep-alive\r\n", vpncln_name,
               //vpn_user, r, bfr+1124,
               bfr + 1024, vpn_remote_host,
               TUNTAPNames[tun_index], vpn_client_ip, vpn_mac[tun_index]
              );
  if(ipv4)
  {
    l += sprintf(bfr + l, "reconnect: %X\r\n", ipv4);
  }

  l += AddRandomLine(x_time, bfr + l);
  //l += sprintf(bfr + l, "\r\n");

  DBGLA("ClSend:%u: %s", l, bfr);

  if(Send(bfr, l) != l )
  {
err_close:
    debug("VPN client: TLS Connection error\n");
    //SecClose(x);
    //CloseSocket(s);
    Close();
    return -3;
  };
#if 0
  if( ! REPool(30000, s) )
  {
    debug("VPN Connection timeout\r\n");
    goto err_close;
  }
#endif
  if( (l = Recv(bfr, sizeof(bfr) - 1) ) <= 0 )
  {
    DBGL("Recv error")
    goto err_close;
  }

  bfr[l] = 0;

  DBGLA("ClRecv: l=%d\r\n%s", l, bfr)

  if( (r = atoui(bfr + 9)) != 200)
  {

    debug("VPN client: server return error %d %.64s...\r\n", r, bfr);

    if(r == 401)
    {
      http_var = (char **) (bfr + 1024);
      rq = bfr;
      prepare_HTTP_var();

      DBGL("")

      if( (t = GetVar(http_var, "WWW_Authenticate") ) )
      {
        DBGLS(t)
        if(strin(t, "Basic ") )
        {
          if(tryes) goto err_close;
          AuthBasic ++ ;
          DBGLS("Basic")
          goto agayn1;
        }

        FindCopyVar(t, "realm",  vpn_realm, sizeof(vpn_realm ));
        FindCopyVar(t, "nonce",  vpn_notice, sizeof(vpn_notice));
        FindCopyVar(t, "opaque", vpn_opaque, sizeof(vpn_opaque));

        DBGLA(" %s %s %s", vpn_realm, vpn_notice, vpn_opaque)

        if(!tryes) {
          //SecClose(x);
          //CloseSocket(s);
          Close();
          tryes ++ ;
          goto agayn1;
        }
      }
    }
    goto err_close;
  }

  http_var = (char **) (bfr + 1024);
  rq = bfr;
  prepare_HTTP_var();

  t = GetVar(http_var, "ip");
  if(t && t[0])
  {
    DBGLS(t)
    n = atouix(t); //ConvertIP(t);
    // DBGLA("%X" , n)
    ipv4 = n;
    if(n) fl |= F_VPN_IPSET;
  }
#if 0
  memset(&ifr, 0, sizeof(ifr) );
  //tun_index = (vpn.fl == F_VPNTAP)?0:1;
  DBGL("")
  sprintf(ifr.ifr_name, "%s%u", TUNTAPNames[tun_index], tuntap_number[tun_index]);

  ifr.ifr_mtu = vpn_mtu[2];
  if( (r = ioctl(rt_fd, SIOCSIFMTU, &ifr) ) < 0 )
    debug("VPN: can't set MTU interface %s: %d %d %s\r\n", ifr.ifr_name, r, errno, strerror(errno) );


  //if(ipv4 != n)
  {
    ipv4 = n;
    ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
    ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = ipv4;
    ioctl(rt_fd, SIOCSIFADDR, &ifr);

    t = GetVar(http_var, "mask");
    if(t && t[0])
    {
      n = atouix(t); //ConvertIP(t);
      if(n)
      {
        m = n;
        ipv4bcast = ipv4 | ~n;

        DBGLA("mask=%X bc=%X", m, ipv4bcast)

        ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
        ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = n;
        ioctl(tuntap_fds[tun_index], SIOCSIFNETMASK, &ifr);

        ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
        ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = ipv4bcast;
        ioctl(rt_fd, SIOCSIFBRDADDR, &ifr);

        if(fl & F_VPNTUN)
        {
          t = GetVar(http_var, "gw");
          if(t && t[0]) n = atouix(t);

          if(n)
          {
            ((struct sockaddr_in *) &ifr.ifr_addr)->sin_family = AF_INET;
            ((struct sockaddr_in *) &ifr.ifr_addr)->sin_addr.s_addr = n;
            ioctl(rt_fd, SIOCSIFDSTADDR, &ifr);
          }
        }

        if( (r = ioctl(rt_fd, SIOCGIFFLAGS, &ifr) ) < 0 )
        {
          debug("VPN: can't get flags interface %s: %d %d %s\r\n", ifr.ifr_name, r, errno, strerror(errno) );
          ifr.ifr_flags = 0;
        }

//    ifr.ifr_flags = IFF_UP | IFF_ALLMULTI | IFF_ECHO | aflag;
        ifr.ifr_flags |= IFF_UP | IFF_ALLMULTI | IFF_DYNAMIC | IFF_AUTOMEDIA | IFF_BROADCAST | IFF_MULTICAST;

        if( (r = ioctl(rt_fd, SIOCSIFFLAGS, &ifr) ) )
          debug("VPN: can't UP %X interface %s: %d %d %s\r\n", ifr.ifr_flags, ifr.ifr_name, r, errno, strerror(errno) );

      }
      else
      {
        DBGLS("NO MASK!!!!!!")
      }
    }
  }
}
t = GetVar(http_var, "gw");
// TODO: set route
if(t && t[0]) n = atouix(t);
ipv4gw = n;
if( vpn_scripts_up[2] && vpn_scripts_up[2][0] )
{
  char *dns = GetVar(http_var, "dns");
  sprintf(bfr, "%s %s%u %u.%u.%u.%u %u.%u.%u.%u %u.%u.%u.%u '%s'", vpn_scripts_up[2],
          TUNTAPNames[2], tuntap_number[2],
          ipv4 & 0xFF, (ipv4 >> 8) & 0xFF, (ipv4 >> 16) & 0xFF,  ipv4 >> 24,
          m & 0xFF,  (m >> 8) & 0xFF,  (m >> 16) & 0xFF,   m >> 24,
          n & 0xFF,  (n >> 8) & 0xFF,  (n >> 16) & 0xFF,   n >> 24,
          (dns) ? dns : ""
         );
  DBGLS(bfr);
  RunScript(bfr);
}
#else
  t = GetVar(http_var, "gw");
  // TODO: set route
  if(t && t[0]) n = atouix(t);
  ipv4gw = n;

  t = GetVar(http_var, "mask");
  if(t && t[0])
  {
    n = atouix(t); //ConvertIP(t);
    if(n)
    {
      client_nmask = n;
      ipv4bcast = ipv4 | ~n;
    }
  }
#ifdef FORLINUX
  t = GetVar(http_var, "mtu");
  if(t && t[0])
  {
    n = atouix(t);
    if(n > MIN_MTU && n < MAX_MTU) vpn_mtu[2] = n;
  }
#endif

#ifdef USE_IPV6

  ipv6gw.ui[0] = 0;
  t = GetVar(http_var, "ipv6");
  if(t)
  {
    t = GetV6Addr(t, tuntap_ipv6a + 2);
    if(t && *t == ' ')
      tuntap_ipv6plen[2] = strtoul(t + 1, 0, 16);

    if(!tuntap_ipv6plen[2])
      tuntap_ipv6plen[2] = 120;
    t = GetVar(http_var, "gw6");
    if(t)
    {
      GetV6Addr(t, &ipv6gw);
    }
  }

#endif

  tmout = GetTickCount();

#ifdef USE_IPV6
  l = sizeof(sa_c6);
#else
  l = sizeof(sa_c);
#endif
  getpeername(s, (sockaddr*) (&sa_c), &l);
  vpn_cln_connected = this;
  tun_up(INDEX_CLIENT, ipv4, client_nmask, ipv4gw, client_dns = GetVar(http_var, "dns"));

#endif
pos_pkt = 0;

SetKeepAliveSock(s);

debug("VPN client: Connection to the server has been established.\n");

t = GetVar(http_var, "Limits");
if(t && t[0])
{
  uint  lm[10];
  char *p = bfr;
  static const char * arr_names[] = {"hour", "day", "month"};

  for(i = 0; i < 9; i++)
  {
    if(!t)
      return 1;
    t = SkipSpace(t);
    lm[i] = strtoul(t, &t, 16);
  }

  for(i = 0; i < 3; i++)
  {
    int j = i * 3;
#ifdef SYSUNIX
    struct tm *ttm;
    ttm = localtime((time_t *) (lm + j + 2) );
#else
    SYSTEMTIME sTim2;
    SYSTEMTIME * const ttm = &sTim2;
    FILETIME ft;
    time2FileTime(lm[j + 2], ft);
    FileTimeToSystemTime(&ft, &sTim2);
#endif
    p += sprintf(p,
                 "per %s:  in: %d out: %d up to: %02u/%02u %02u:%02u\r\n",
                 arr_names[i],
                 lm[j],
                 lm[j + 1],
                 ttm->tm_mday, ttm->tm_mon + 1, ttm->tm_hour, ttm->tm_min);
  }
  debug("Limit left:\r\n%s", bfr);
}


return 1;
}

ulong WINAPI VPNClient(void *)
{
  VPNclient         vpn;
  timeval  TVal;

  int r;
#ifndef VPN_WIN
  int vpn_client_fd;
#endif
  int max_fd;
  fd_set set, er_set;
  union {
    short pkt_len;
    uchar pkt[MAX_MTU + 4];
  };

  s_aflg |= AFL_VPNCLN;
  DBGL("")
  memset(&vpn, 0, sizeof(vpn));

  //vpn.tun_index=0;
  //if(TAP_SEPARATE)
  {
    vpn.tun_index = INDEX_CLIENT;
    if(TAP_CLIENT) {
      vpn.fl = F_VPNTAP;
      TUNTAPNames[2] = "tap";
#ifdef VPN_LINUX
      tuntap_flags[2] = IFF_TAP | IFF_NO_PI;
#endif
    }
    else
    {
      vpn.fl = F_VPNTUN;
      TUNTAPNames[2] = "tun";
#ifdef VPN_LINUX
      tuntap_flags[2] = IFF_TUN | TUN_PI;
#endif
    }
  }

#ifndef VPN_WIN
  if(tuntap_fds[vpn.tun_index] < 0 ) tun_alloc(vpn.tun_index);
  if(tuntap_fds[vpn.tun_index] < 0 )  {
    s_aflg &= ~AFL_VPNCLN;
    return -1;
  }
  DBGL("")

  vpn_client_fd = tuntap_fds[vpn.tun_index];
#else
  if(tuntap_fds[vpn.tun_index] == INVALID_HANDLE_VALUE ) tuntap_fds[vpn.tun_index] = win_tun_open(INDEX_CLIENT);//vpnIfNames[vpn.tun_index]);
  if(tuntap_fds[vpn.tun_index] == INVALID_HANDLE_VALUE ) return -1;
#endif


  vpn.ipv4 = 0;
  while(is_no_exit & RUN_VPNCL)
  {
    if( (r = vpn.ClientConnect(&vpn.tls)) < 0 )
    {
#if defined(VPNCLIENT_ONLY) && ! defined(SYSUNIX)
      UpdateVPNStatInfo(0);
#endif // VPNCLIENT_ONLY

      DBGL("")
      if(r < -4)
      {
        DBGL("client exit");
        return -1;
      }
      for(r = 0; r < 60; r++)
      {
        Sleep(1000);
        if(!(is_no_exit & RUN_VPNCL))
          break;
      }
    }
    else
    {
      FD_ZERO(&set);
      FD_ZERO(&er_set);
#ifdef VPN_WIN
      max_fd = vpn.s;
#else
      max_fd = vpn_client_fd;
      if(vpn_client_fd < vpn.s) max_fd = vpn.s;
#endif

      while(is_no_exit & RUN_VPNCL)
      {
#ifndef VPN_WIN
        FD_SET(vpn_client_fd, &set);
        FD_SET(vpn_client_fd, &er_set);
#else
#ifdef VPNCLIENT_ONLY
        UpdateVPNStatInfo(1);
#endif // VPNCLIENT_ONLY
#endif
        FD_SET(vpn.s, &set);
        FD_SET(vpn.s, &er_set);
        TVal.tv_sec = 1;
        TVal.tv_usec = 500000;
        if( (select(max_fd + 1, &set, 0, &er_set, &TVal)) > 0 )
        {
          if(FD_ISSET(vpn.s, &er_set)) goto err_s;
#ifndef VPN_WIN
          if(FD_ISSET(vpn_client_fd, &er_set)) goto err_vpn;
          if(FD_ISSET(vpn_client_fd, &set))
          {
            if( (pkt_len = read(vpn_client_fd, pkt + 2, MAX_MTU)) <= 0 )
            {
              DBGLA("VPN client error %d %s\r\n", errno, strerror(errno))
err_vpn:
              vpn_client_fd = ReInitTUNTAP("read", vpn.tun_index);
              if(vpn_client_fd < 0)
                return -1;
              max_fd = vpn_client_fd;
              if(vpn_client_fd < vpn.s) max_fd = vpn.s;
            }
            else {
              DBGLA("send %u", pkt_len)
              vpn.Send(pkt, pkt_len + 2);
            }
          }
#endif
          if(FD_ISSET(vpn.s, &set))
          {
            if(vpn.RecvPkt() < 0)
            {
err_s:
              AddToLog(0, vpn.s, &vpn.sa_c46, FmtShortVPN, "VPN client: connection closed. ", vpn.Tin, vpn.Tout, (GetTickCount() - vpn.tmout) / 1000, "" );
              //SecClose(&vpn.tls);
              //CloseSocket(vpn.s);

//               vpn.Close();
//               RunDownScript(vpn.tun_index, vpn.ipv4);
              break;
            }
          }
        }
      }

#ifdef  VPN_UPDATE_NET
      RestoreGW6();
      if(old_ipv4gw) {
        UpdateDefaultGW(old_ipv4gw, 0, 1);
        DelIPAddres(INDEX_CLIENT);
      }
#endif // VPN_UPDATE_NET
      vpn.Close();

      RunDownScript(vpn.tun_index, vpn.ipv4);
      debug("VPN client diconnected");
    }
  }

  vpn_cln_connected = 0;
#if defined(VPNCLIENT_ONLY) && ! defined(SYSUNIX)
  UpdateVPNStatInfo(1);
#endif // VPNCLIENT_ONLY
  VPN_Done();
  s_aflg &= ~AFL_VPNCLN;

  return 0;
}

EXTERN_C_END
