rem Example of a script that the client calls when a connection is established
rem Arguments:
rem  <if_index> <ip> <netmask> <gw> "<if_name>" "<dns servers>" <ip_of_remote_vpn_server> <ipv6/prefix> <ipv6_gw>

echo ON

set "TARGET_IF=%~1"
set "VPN_IP=%~2"
set "VPN_MASK=%~3"
set "VPN_GW=%~4"
set "IF_NAME=%~5"
set "VPN_DNS=%~6"
set "VPN_SERVER=%~7"
set "VPN_IPV6=%~8"
set "VPN_IPV6_GW=%~9"

echo if:"%TARGET_IF%" ("%IF_NAME%")  ip:%VPN_IP% mask:%VPN_MASK% gw:%VPN_GW% dns:"%VPN_DNS%" remote:%VPN_SERVER% ipv6:%VPN_IPV6% ipv6_gw:%VPN_IPV6_GW%

rem Set IPv4 address on the VPN interface
netsh interface ipv4 set address name="%TARGET_IF%" static %VPN_IP% %VPN_MASK% %VPN_GW%

rem Locale-independent auto-detection of the current IPv4 default gateway
for /f "tokens=3" %%G in ('route print -4 0.0.0.0 ^| findstr /R /C:"0\.0\.0\.0 *0\.0\.0\.0"') do (
    if not defined ORIGINAL_GW set "ORIGINAL_GW=%%G"
)
rem Uncomment the next line to override auto-detection manually:
rem set "ORIGINAL_GW=192.168.1.1"

rem !!! Uncomment the next lines to redirect all IPv4 traffic to the VPN !!!
rem if not "%ORIGINAL_GW%"=="" (
rem     echo %VPN_SERVER% | findstr ":" >nul
rem     if errorlevel 1 route ADD %VPN_SERVER% MASK 255.255.255.255 %ORIGINAL_GW%
rem     route DELETE 0.0.0.0 MASK 0.0.0.0 %ORIGINAL_GW%
rem )
rem route ADD 0.0.0.0 MASK 0.0.0.0 %VPN_GW%

rem !!! Uncomment the next lines to set IPv4 DNS servers from argument %5 !!!
rem if not "%VPN_DNS%"=="" (
rem     netsh interface ipv4 delete dnsservers name="%TARGET_IF%" all >nul 2>&1
rem     set "DNS_IDX=1"
rem     for %%D in (%VPN_DNS:,= %) do (
rem         call netsh interface ipv4 add dnsservers name="%TARGET_IF%" address=%%D index=%%DNS_IDX%%
rem         set /a DNS_IDX+=1
rem     )
rem )

rem !!! Uncomment the next lines to set IPv6 address and redirect all IPv6 traffic to the VPN !!!
rem if not "%VPN_IPV6%"=="" (
rem     netsh interface ipv6 set address interface="%TARGET_IF%" address=%VPN_IPV6%
rem )
rem if not "%VPN_IPV6_GW%"=="" (
rem     rem If connected to the VPN server over IPv6, add a /128 host route via the physical IPv6 gateway
rem     echo %VPN_SERVER% | findstr ":" >nul
rem     if not errorlevel 1 (
rem         for /f "tokens=1,3,4" %%A in ('route print -6 ^| findstr /R /C:"::/0"') do (
rem             if not defined SAVED_IPV6_IF (
rem                 set "SAVED_IPV6_IF=%%A"
rem                 set "SAVED_IPV6_ORIG_GW=%%C"
rem                 netsh interface ipv6 add route %VPN_SERVER%/128 interface="%%A" nexthop=%%C >nul 2>&1
rem             )
rem         )
rem     )
rem     netsh interface ipv6 add route ::/0 interface="%TARGET_IF%" nexthop=%VPN_IPV6_GW% metric=1
rem )


rem !!! We can save state to %TEMP% for the disconnect (down) script.  Unkoment  the next lines for that:
rem set "STATE_FILE=%TEMP%\vpn_state_%TARGET_IF%.bat"
rem (
rem     echo set "IF=%TARGET_IF%"
rem     echo set "GW=%ORIGINAL_GW%"
rem     echo set "SERVER=%VPN_SERVER%"
rem     echo set "IPV6=%VPN_IPV6%"
rem     echo set "IPV6_GW=%VPN_IPV6_GW%"
rem     echo set "IPV6_IF=%SAVED_IPV6_IF%"
rem     echo set "IPV6_ORIG_GW=%SAVED_IPV6_ORIG_GW%"
rem ) > "%STATE_FILE%"
