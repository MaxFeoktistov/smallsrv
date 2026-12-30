/*
 * Copyright (C) 1999-2023 Maksim Feoktistov.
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


#ifndef VPN_H
#define VPN_H
#ifdef VPN_LINUX
#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/ip6.h>
#include <net/ethernet.h>
#include <net/route.h>
#include <net/if_arp.h>
#include <net/if.h>

#ifdef  __has_include
#if __has_include(<linux/ipv6.h>)
#define  has_linux_ipv6
#endif
#endif

#if defined(has_linux_ipv6) && ! defined(AT_ARM)
//#include <linux/if.h>
//#ifdef __UAPI_DEF_IF_NET_DEVICE_FLAGS
#include <linux/ipv6.h>
//#endif // __UAPI_DEF_IF_NET_DEVICE_FLAGS
#else
//#warning "Local declaration"
struct in6_ifreq {
   struct in6_addr ifr6_addr;
   unsigned int    ifr6_prefixlen;
   int             ifr6_ifindex;
};
extern "C" unsigned int if_nametoindex(const char *ifname);
#endif

#include <linux/if_tun.h>

#include "srv.h"

#elif defined(VPN_WIN)

#include "srv.h"
#include <tap-windows.h>
#include <nethdr.h>
#else
// TODO: not Linux TUN/TAP
#endif


//#define MAX_MTU  1602
#define MIN_MTU  1024
#define MAX_MTU  16384

extern "C" {

#ifndef ARPOP_REQUEST
/* ARP protocol opcodes. */
#define	ARPOP_REQUEST	1		/* ARP request.  */
#define	ARPOP_REPLY	2		/* ARP reply.  */
#define	ARPOP_RREQUEST	3		/* RARP request.  */
#define	ARPOP_RREPLY	4		/* RARP reply.  */
#define	ARPOP_InREQUEST	8		/* InARP request.  */
#define	ARPOP_InREPLY	9		/* InARP reply.  */
#define	ARPOP_NAK	10		/* (ATM)ARP NAK.  */
#endif

struct arp_pkt
{
    unsigned short int hrd;          /* Format of hardware address.  */
    unsigned short int pro;          /* Format of protocol address.  */
    unsigned char hln;               /* Length of hardware address.  */
    unsigned char pln;               /* Length of protocol address.  */
    unsigned char op_hi;           /* ARP opcode (command).  */
    unsigned char op;           /* ARP opcode (command).  */
    /* Ethernet looks like this : This bit is variable sized
       however...  */
    unsigned char sha[6];   /* Sender hardware address.  */
    unsigned int  sip;          /* Sender IP address.  */
    unsigned char tha[6];   /* Target hardware address.  */
    unsigned int  tip;          /* Target IP address.  */
} PACKED;



struct VPN_TUNPacket
{
  ushort len;
#ifdef USE_TUN_PI
#error "use pi"
  ushort tun_flags;
  ushort tun_proto;
#endif
#if 0
  def BIG_ENDIAN

#define ETHERTYPE_IP_LE     ETHERTYPE_IP
#define ETHERTYPE_IPV6_LE   ETHERTYPE_IPV6
#define ETHERTYPE_ARP_LE    ETHERTYPE_ARP
#define ETHERTYPE_REVARP_LE ETHERTYPE_REVARP

#else

#define ETHERTYPE_IP_LE          8
#define ETHERTYPE_IPV6_LE   0xDD86
#define ETHERTYPE_ARP_LE    0x0608
#define ETHERTYPE_REVARP_LE	0x3580

#endif
  union {
    struct iphdr  ip4;
    struct ip6_hdr ip6;
  };
} PACKED ;

struct VPN_TAPPacket
{
  ushort len;
  struct ether_header eth;
  union {
    struct iphdr   ip4;
    struct ip6_hdr ip6;
    struct arp_pkt arp;
  };
} PACKED ;

#if __BYTE_ORDER__  ==  __ORDER_BIG_ENDIAN__

#define MCAST_DETECT  0xE0000000
#define MCAST_MASK    0xF0000000

#else

#define MCAST_DETECT  0xE0
#define MCAST_MASK    0xF0

#endif

#define BROADCAST_ANY 0xFFFFffff

struct limitPerTime {
  time_t end;
  u64   in_bytes;
  u64   out_bytes;
};

struct VPNUserLimit
{
  VPNUserLimit *next;
  User *usr;
  union{
    sockaddr_in6 sa_c6;
    sockaddr_in sa_c;
    TSOCKADDR sa_c46;
  };
  limitPerTime lim[3];
  u64 in;
  u64 out;
  u64 in_fast;
  u64 out_fast;
  /*
  time_t start_hour;
  time_t start_day;
  time_t start_mounth;
  u64  in_bites;
  u64  out_bites;
  u64  in_hour;
  u64  out_hour;
  u64  in_day;
  u64  out_day;
  u64  in_mounth;
  u64  out_mounth;
  */

  void UpdateFast();
  int UpdateIn(uint l);
  int UpdateOut(uint l);
};

struct VPNclient : public Req
{

  OpenSSLConnection tls;

  union{
    long long macl;
    uint mac[2];
    uchar macb[6];
  };
  uint  ipv4;
  uint  ipv4bcast;
  uint  ipv4gw;
  VPNUserLimit *limits;

#ifdef USE_IPV6
  //in6_addr ipv6[2];
  addr_v6_t ipv6[2];
#endif
  int  pos_pkt;
  union {
    ushort pkt_len;
    uchar pkt[MAX_MTU+ 2 + sizeof(struct ether_header) ];
    VPN_TUNPacket tunpkt;
    VPN_TAPPacket tappkt;
  };
#define tun_index postsize

  int RecvPkt();
  int SendIsUs(uchar *pktl, int tuntap);
#define PKT_NOT_US  0
#define PKT_US      1
#define PKT_BCAST   2

  int ClientConnect(OpenSSLConnection *x);
  int CheckVPNLimits();
  //int CheckVPNLimit(limitPerTime *lpt, int ind, time_t current);
  VPNUserLimit *SetLimit();
  void UpdateLimits();

};

struct icmp_echo {
  /*  header */
  u8 type;
  u8 code;
  u16 checksum;

  u16 ident;
  u16 seq;

  /*  data */
  char data[64];
} PACKED ;



extern VPNclient **vpn_list;

extern maxFdSet maxVPNset;
#define VPNset maxVPNset.set
#define vpn_max_fd maxVPNset.max_fd

extern int vpn_max;
extern int vpn_count;
//volatile
extern shs_mutex_t vpn_mutex;

extern char* tuntap_ipv4[3];
extern char* tuntap_ipv4nmask[3];
extern char* tuntap_ipv6[3];
extern uint tuntap_ipv6plen[3];
extern uint vpn_rescan_us;
extern char* vpn_first_remote_ipc[2];
extern uint vpn_first_remote_ip[2];
extern uint vpn_total_remote_ip[2];
extern uint vpn_next_remote_ip[2];
//unsigned long long vpn_amask_remote_ip[2];
extern uint vpn_allocated_remote_ip;
extern uint vpn_gw[2];
extern uint vpn_nmask[2];
extern char *vpn_dns[2];
extern char *vpn_scripts_up[3];
extern char *vpn_scripts_down[3];

extern uint vpn_rescan_us;
extern unsigned long long VPNdroped;
extern unsigned long long VPNsendet;
extern unsigned long long VPNreceved;

extern char *vpn_remote_host;
extern char *vpn_passw;
extern char *vpn_user;
extern VPNclient * vpn_cln_connected;

extern const char * TUNTAPNames[3];
extern int vpn_mtu[3];
extern int  tuntap_number[3];
extern char *tundev;
extern int vpn_client_port;
extern VPNUserLimit *vpn_limits;
extern char *vpn_limit_fname;

extern char* tuntap_ipv6[3];
extern uint tuntap_ipv6plen[3];
extern addr_v6_t tuntap_ipv6a[3];
extern addr_v6_t ipv6gw;
extern char* vpn_first_remote_ip6c[2];
extern uint vpn_first_remote_ip[2];
extern addr_v6_t vpn_first_remote_ip6[2];


#ifdef VPN_WIN
extern char * vpnIfNames[3];
HANDLE tun_alloc(int idx);
#else
int tun_alloc(int idx);
#endif



void CloseVPNClient(int i);
int ReInitTUNTAP(char *reason, int i);
ulong WINAPI VPN_Thread(void *);
void  CloseTunTap();
int VPN_Init();
void VPN_Done();


ulong WINAPI VPNClient(void *);
void SaveVPNLimits();
void LoadVPNLimits();
void ClearLimits(uint end, uint pp);
void VPNSaveLimit();
void VPNLoadLimit();
void UpdateIPv6(int idx);

}
#endif
