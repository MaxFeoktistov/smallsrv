rem Example of script that server call when connection estabilished
rem Arguments:
rem  <if_index> <ip> <netmask> <gw> "<if_name>" <ipv6/prefix>


echo ON

echo if: %1 (%5) ip: %2 mask: %3  gw: %4  ipv6: %6

rem !!!  Example for IPv4  address
rem netsh interface ipv4 set address name="%1" static %2 %3 %4

rem !!! Example for static addres:
rem  netsh interface ipv4 set address name="Local Area Connection 4" static 192.168.111.1 255.255.255.0 192.168.111.1

rem !!! Example to set DNS servers:
rem netsh interface ipv4 add dnsservers %1 address=8.8.8.8 index=1

rem !!! Example to set IPv6 address:
rem if not "%6"=="" (
rem     netsh interface ipv6 set address interface="%1" address=%6
rem )

