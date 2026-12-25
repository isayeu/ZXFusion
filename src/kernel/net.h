#ifndef ZX_FUSION_NET_H
#define ZX_FUSION_NET_H

int net_init(void);
void net_configure_dhcp(void);
int net_is_ready(void);
void net_get_mac(unsigned char mac[6]);
void net_get_ip(unsigned char address[4]);
void net_get_netmask(unsigned char mask[4]);
void net_get_gateway(unsigned char address[4]);
void net_get_dns(unsigned char address[4]);
unsigned int net_get_prefix(void);
void net_configure_static(const unsigned char address[4],
                          const unsigned char netmask[4],
                          const unsigned char gateway[4],
                          const unsigned char dns[4]);
void net_override_dns(const unsigned char dns[4]);
void net_set_renew_override(unsigned int seconds);
void net_set_lease_override(unsigned int seconds);
int net_dhcp_acquired(void);
int net_ping(const unsigned char address[4], unsigned long long *elapsed_ticks);
int net_dns_resolve(const unsigned char *hostname, unsigned int hostname_length,
                    unsigned char address[4]);
void net_poll(void);
int net_tcp_listen(unsigned short port, unsigned int owner_pid);
int net_tcp_listen_dynamic(unsigned int owner_pid, unsigned short *assigned_port);
int net_tcp_unlisten(unsigned short port, unsigned int owner_pid);
int net_tcp_connect(const unsigned char address[4], unsigned short port,
                    unsigned int owner_pid);
void net_tcp_close_owner(unsigned int owner_pid);
int net_tcp_accept(unsigned int owner_pid);
int net_tcp_accept_connection(unsigned int owner_pid);
int net_tcp_accept_connection_on(unsigned short port, unsigned int owner_pid);
int net_tcp_receive(unsigned int owner_pid, unsigned char *buffer, unsigned int capacity);
int net_tcp_send(unsigned int owner_pid, const unsigned char *buffer, unsigned int length);
int net_tcp_receive_handle(unsigned int owner_pid, unsigned int handle,
                           unsigned char *buffer, unsigned int capacity);
int net_tcp_send_handle(unsigned int owner_pid, unsigned int handle,
                        const unsigned char *buffer, unsigned int length);
void net_tcp_close_handle(unsigned int owner_pid, unsigned int handle);
void net_tcp_close(unsigned int owner_pid);

#endif
