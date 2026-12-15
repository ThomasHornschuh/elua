#ifndef ELUA_AGENT_TASK_H
#define ELUA_AGENT_TASK_H

/* The shell uses these operations; socket state remains private to task.c. */
const char *agent_task_status(void);
int agent_task_is_off(void);
int agent_task_is_configured(void);
int agent_task_set_key(const char *key);
int agent_task_configure(const char *host, const char *port);
void agent_task_connect(void);
void agent_task_disconnect(void);
#endif
