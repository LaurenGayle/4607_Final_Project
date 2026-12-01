/*
 * LCD driver: 16x2 HD44780 behind a PCF8574 I2C expander.
 */
#ifndef DEMO_LCD_H
#define DEMO_LCD_H

/* Sets up I2C, finds the backpack's address and initialises the LCD. */
void lcd_init(void);

/* Writes a full 16-character line (padded with spaces), only if it changed.
 * row is 0 or 1. */
void lcd_print_line(int row, const char *text);

#endif /* DEMO_LCD_H */
