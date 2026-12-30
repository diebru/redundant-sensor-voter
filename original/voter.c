#include <linux/module.h>
#include <asm/io.h> 
#include <asm/rtai.h> 
#include <rtai_shm.h> 
#include <rtai_sched.h>
#include "parameters.h"
#include <linux/moduleparam.h>
//TODO: Aggiungere header file necessari

static RTIME ora; //ok
static RTIME tick_period; //ok 
static RT_TASK task[3]; //ok
static struct raw_sensors_data *RSD; //ok
static struct processed_sensors_data *PSD; //ok
//TODO: definizioni variabili globali e puntatori alle shared memory

static int temperature = 1;
module_param(temperature,int,0664); 

static int speed = 1;
module_param(speed,int,0664);

static int altitude = 1;
module_param(altitude,int,0664); 


static void fun(long t){
	int overrun = 0;
	long long slack;
	int i, j;
	while(1){
		if(t == 0){ //funzione per la temperatura
			for(i = 0; i < TEMP_SIZE - 1; i++)
				for(j = 0; j < TEMP_SIZE; j++)
					if(RSD->temperatures[i] == RSD->temperatures[j]){
						PSD->temperature = RSD->temperatures[i];
						i=TEMP_SIZE;
						j=i;
					}
		}
		else if(t == 1){ //funzione per la velocità
			for(i = 0; i < SPEED_SIZE - 1; i++)
				for(j = 0; j < SPEED_SIZE; j++)
					if(RSD->speeds[i] == RSD->speeds[j]){
						PSD->speed = RSD->speeds[i];
						i=SPEED_SIZE;
						j=i;
					}
		}
		else if(t == 2){ //funzione per la altitudine
			for(i = 0; i < ALTITUDE_SIZE - 1; i++)
				for(j = 0; j < ALTITUDE_SIZE; j++)
					if(RSD->altitudes[i] == RSD->altitudes[j]){
						PSD->altitude = RSD->altitudes[i];
						i=ALTITUDE_SIZE;
						j=i;
					}
		}
	
		slack = count2nano(next_period()-rt_get_time());
		overrun = rt_task_wait_period(); 
		if(overrun == RTE_TMROVRN) rt_printk("OVERRUN del task, slack:%lld\n",slack); 
	}
}
//TODO: implementazione funzioni dei task per temperature, speed, altitude



int init_module(void)
{
	
	if(temperature != 0) rt_task_init_cpuid(&task[0], (void*)fun, 0, STACK_SIZE, 0, 0, 0, 0);
	if(speed != 0) rt_task_init_cpuid(&task[1], (void*)fun, 1, STACK_SIZE, 0, 0, 0, 0);
	if(altitude != 0) rt_task_init_cpuid(&task[2], (void*)fun, 2, STACK_SIZE, 0, 0, 0, 0);

	//TODO: inizializzazione task
	
	RSD = rtai_kmalloc(RAW_SEN_SHM, sizeof(struct raw_sensors_data));
	PSD = rtai_kmalloc(PROC_SEN_SHM, sizeof(struct processed_sensors_data));	
	//TODO: allocazione shared memory

	tick_period = nano2count(TICK_TIME);
	ora = rt_get_time() + 4 * tick_period;

	if(temperature != 0) rt_task_make_periodic(&task[0], ora, tick_period);
	if(speed != 0) rt_task_make_periodic(&task[1], ora, 2*tick_period);
	if(altitude != 0) rt_task_make_periodic(&task[2], ora, 4*tick_period);
	//TODO: avvio task periodici

	rt_spv_RMS(0);
	//TODO: scheduling con rate monotonic
	return 0;
}


void cleanup_module(void)
{	

	if(temperature != 0) rt_task_delete(&task[0]);
	if(speed != 0) rt_task_delete(&task[1]);
	if(altitude != 0) rt_task_delete(&task[2]);

	rtai_kfree(RAW_SEN_SHM);
	rtai_kfree(PROC_SEN_SHM);
	//TODO: rimozione task e shared memory	
}

