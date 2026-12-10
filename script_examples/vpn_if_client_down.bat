rem Example of a script that the client calls when a connection is closed
rem Arguments:
rem <if_index> <ip> "<if_name>" <ip_of_vpn_server> <ipv6/prefix>

echo ON

set "TARGET_IF=%~1"

echo VPN client interface DOWN script for %TARGET_IF% (%3)

rem !!! If we save state file uncomment next blocks
rem set "STATE_FILE=%TEMP%\vpn_state_%TARGET_IF%.bat"
rem if exist "%STATE_FILE%" (
rem     call "%STATE_FILE%"
rem !!! Restore IPv4 routes (if IPv4 traffic was redirected)
rem     if not "%GW%"=="" (
rem         route DELETE 0.0.0.0 MASK 0.0.0.0
rem         route ADD 0.0.0.0 MASK 0.0.0.0 %GW%
rem         if not "%SERVER%"=="" (
rem             echo %SERVER% | findstr ":"
rem             if errorlevel 1 route DELETE %SERVER% MASK 255.255.255.255
rem         )
rem     )
rem
rem !!! If we use IPv6  Remove IPv6 routes and IPv6 address
rem     if not "%IPV6_GW%"=="" (
rem         netsh interface ipv6 delete route ::/0 interface="%TARGET_IF%" nexthop=%IPV6_GW%
rem     )
rem     if not "%IPV6_IF%"=="" (
rem         netsh interface ipv6 delete route %SERVER%/128 interface="%IPV6_IF%" nexthop=%IPV6_ORIG_GW%
rem     )
rem     if not "%IPV6%"=="" (
rem         netsh interface ipv6 delete address interface="%TARGET_IF%" address=%IPV6%
rem     )
rem
rem     rem 3. Clean up the temporary state file
rem     del /f /q "%STATE_FILE%"
rem )
rem

rem !!! Without save state: Direct original GW and uncomment the next lines:
rem set "ORIGINAL_GW=192.168.1.1"
rem route DELETE 0.0.0.0
rem route ADD 0.0.0.0 MASK 0.0.0.0 %ORIGINAL_GW%

