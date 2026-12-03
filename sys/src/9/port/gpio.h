/*
 * 9space: a GPIO controller for #γ (devpin.c, gpio(3)).  The device
 * keeps the files, the pins' uses and the readers of event; the
 * controller the pins themselves.  Every function but pending is
 * called with the device's lock held (ilock); pending from the
 * device's interrupt, the lock held too.
 */
typedef struct Gpioctlr Gpioctlr;

enum {
	/* a pin's interrupt: its trigger and polarity */
	Gpioedge	= 0,
	Gpiolevel,

	Gpiohigh	= 0,
	Gpiolow,
	Gpioboth,
};

struct Gpioctlr {
	char	*name;
	int	npin;
	int	irq;		/* for intrenable, or -1: no interrupts */
	int	tbdf;		/* intrenable's */

	int	(*valid)(Gpioctlr*, int pin);
	/* the pin as an interrupt (masked until watched), driven, an input, neither: 0, or -1 */
	int	(*intr)(Gpioctlr*, int pin, int trigger, int polarity);
	int	(*out)(Gpioctlr*, int pin, int v);
	int	(*in)(Gpioctlr*, int pin);	/* read only; nil: none */
	void	(*off)(Gpioctlr*, int pin);
	void	(*mask)(Gpioctlr*, int pin, int on);
	/*
	 * from the interrupt: the pins whose interrupt came set in pend
	 * (a bit each), each masked, the controller's status cleared
	 */
	void	(*pending)(Gpioctlr*, uchar *pend);
	/* the controller's interrupts on, once their handler is in (nil: nothing to do) */
	void	(*on)(Gpioctlr*);
	/* ctl's line for a pin in use, after "pin N int|out " */
	char*	(*state)(Gpioctlr*, char *s, char *e, int pin);

	void	*aux;
};

void	addgpioctlr(Gpioctlr*);
