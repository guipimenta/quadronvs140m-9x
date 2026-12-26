/* evodrv.vxd <-> evodrv.exe (T61) and evosim.exe (Wine) */
#define EVODRV_MODE 0x7201      /* in: w, h, bpp */
#define EVODRV_SIM  0x7202      /* in: evosim_t, stays where it is */
#define EVODRV_LOG  4096
typedef struct
{
	unsigned long (__cdecl *rd)(unsigned long);
	void (__cdecl *wr)(unsigned long, unsigned long);
	unsigned char *vram;
} evosim_t;
typedef struct
{
	unsigned long result, stat, sv, put, get;
	nv_evo_fail_t first;
	char log[EVODRV_LOG];
} evodrv_out_t;
