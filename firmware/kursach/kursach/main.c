/*
 * kursach.c
 *
 * Created: 02.11.2025 14:18:23
 * Author : belyaev
 *
 */

#define F_CPU 8000000UL
#include <avr/io.h>
#include <util/delay.h>
#include <avr/interrupt.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

// Глобальные переменные
volatile uint32_t total_distance_m = 0;
volatile uint16_t S_distance = 0;
volatile uint8_t write_flag = 0;
volatile uint8_t read_memory_flag = 0;
volatile uint8_t clear_memory_flag = 0;
volatile uint16_t last_fuel_freq = 0;
volatile uint32_t last_capture_time = 0;
volatile uint16_t timer1_overflows = 0;

// Константы
#define KM_STORE_METERS 10000UL
#define EEPROM_START_ADDR 0x0000
#define EEPROM_MAX_RECORDS 0x7FFF
#define MAX_DISTANCE_M 1000000UL

// LCD 
#define LCD_CTRL_PORT PORTD
#define LCD_CTRL_DDR DDRD
#define LCD_RS PD4
#define LCD_EN PD6
#define LCD_DATA_PORT PORTC
#define LCD_DATA_DDR DDRC

// LCD функции
// Рисунок 10 - Граф-схемы вспомогательных подпрограмм ЖКИ-индикатора
void lcd_pulse_en(void)
{
    LCD_CTRL_PORT |= (1 << LCD_EN);
    _delay_us(1);
    LCD_CTRL_PORT &= ~(1 << LCD_EN);
    _delay_us(100);
}

// Рисунок 10 - Граф-схемы вспомогательных подпрограмм ЖКИ-индикатора
void lcd_write_nibble(uint8_t nibble)
{
    LCD_DATA_PORT &= ~0x0F;
    LCD_DATA_PORT |= (nibble & 0x0F);
    lcd_pulse_en();
}

// Рисунок 10 - Граф-схемы вспомогательных подпрограмм ЖКИ-индикатора
void lcd_cmd(uint8_t cmd)
{
    LCD_CTRL_PORT &= ~(1 << LCD_RS);
    lcd_write_nibble(cmd >> 4);
    lcd_write_nibble(cmd & 0x0F);
    _delay_ms(2);
}

// Рисунок 10 - Граф-схемы вспомогательных подпрограмм ЖКИ-индикатора
void lcd_data(uint8_t data)
{
    LCD_CTRL_PORT |= (1 << LCD_RS);
    lcd_write_nibble(data >> 4);
    lcd_write_nibble(data & 0x0F);
    _delay_ms(2);
}

// Рисунок 9 - Граф-схема инициализации ЖКИ-индикатора
void lcd_init(void)
{
    LCD_DATA_DDR |= 0x0F;
    LCD_CTRL_DDR |= (1 << LCD_RS) | (1 << LCD_EN);
    _delay_ms(15);
    lcd_write_nibble(0x03);
    _delay_ms(5);
    lcd_write_nibble(0x03);
    _delay_us(150);
    lcd_write_nibble(0x02);
    lcd_cmd(0x28);
    lcd_cmd(0x0C);
    lcd_cmd(0x06);
    lcd_cmd(0x01);
    _delay_ms(2);
}

// Рисунок 10 - Граф-схемы вспомогательных подпрограмм ЖКИ-индикатора
void lcd_puts(const char *s)
{
    while (*s)
    {
        lcd_data(*s++);
    }
}

// Рисунок 10 - Граф-схемы вспомогательных подпрограмм ЖКИ-индикатора
void lcd_gotoxy(uint8_t x, uint8_t y)
{
    uint8_t addr = (y == 0) ? 0x00 : 0x40;
    addr += x;
    lcd_cmd(0x80 | addr);
}

// USART функции 
// Рисунок 6 - Граф-схема настройки USART
void usart_init(uint16_t ubrr)
{
    UBRRH = (uint8_t)(ubrr>>8);
    UBRRL = (uint8_t)ubrr;
    UCSRB = (1<<TXEN)|(1<<RXEN)|(1<<RXCIE);
    UCSRC = (1<<URSEL)|(1<<UCSZ1)|(1<<UCSZ0);
}

// Рисунок 8 - Граф-схема отправки символа по USART
void usart_send(char c)
{
    while (!(UCSRA & (1<<UDRE)));
    UDR = c;
}

// Рисунок 7 - Граф-схема отправки строки по USART
void usart_puts(const char *s)
{
    while (*s) usart_send(*s++);
}

// SPI функции
// Рисунок 4 - Граф-схема настройки SPI
void spi_init(void)
{
    DDRB |= (1<<PB2)|(1<<PB3)|(1<<PB5);
    DDRB &= ~(1<<PB4);
    SPCR = (1<<SPE)|(1<<MSTR)|(1<<SPR0);
    PORTB |= (1<<PB2);
}

// Рисунок 5 - Граф-схема передачи данных по SPI
uint8_t spi_transfer(uint8_t data)
{
    SPDR = data;
    while (!(SPSR & (1<<SPIF)));
    return SPDR;
}

// EEPROM функции
// Рисунок 18 - Граф-схемы вспомогательных подпрограмм для флеш-памяти
void eeprom_write_byte(uint16_t addr, uint8_t data)
{
    PORTB &= ~(1<<PB2);
    spi_transfer(0x06);
    PORTB |= (1<<PB2);
    PORTB &= ~(1<<PB2);
    spi_transfer(0x02);
    spi_transfer((addr >> 8) & 0xFF);
    spi_transfer(addr & 0xFF);
    spi_transfer(data);
    PORTB |= (1<<PB2);
    _delay_ms(10);
}

// Рисунок 18 - Граф-схемы вспомогательных подпрограмм для флеш-памяти
uint8_t eeprom_read_byte(uint16_t addr)
{
    uint8_t val;
    PORTB &= ~(1<<PB2);
    spi_transfer(0x03);
    spi_transfer((addr >> 8) & 0xFF);
    spi_transfer(addr & 0xFF);
    val = spi_transfer(0x00);
    PORTB |= (1<<PB2);
    return val;
}
void eeprom_write_u16(uint16_t addr, uint16_t value)
{
    eeprom_write_byte(addr, (uint8_t)(value >> 8));
    eeprom_write_byte(addr+1, (uint8_t)(value & 0xFF));
}
uint16_t eeprom_read_u16(uint16_t addr)
{
    uint16_t hi = eeprom_read_byte(addr);
    uint16_t lo = eeprom_read_byte(addr+1);
    return (hi << 8) | lo;
}

// Рисунок 18 - Граф-схемы вспомогательных подпрограмм для флеш-памяти
void flash_read_record(uint16_t record_index, uint16_t *km, uint16_t *fuel_x100)
{
    uint16_t addr = EEPROM_START_ADDR + record_index*4;
    *km = eeprom_read_u16(addr);
    *fuel_x100 = eeprom_read_u16(addr+2);
}

// Рисунок 18 - Граф-схемы вспомогательных подпрограмм для флеш-памяти
uint16_t find_next_free_record_index(void)
{
    uint16_t idx = 0;
    while(1)
    {
        uint16_t km, fuel;
        flash_read_record(idx, &km, &fuel);
        if (km == 0xFFFF && fuel == 0xFFFF) break;
        idx++;
        if (idx >= EEPROM_MAX_RECORDS) break;
    }
    return idx;
}

// Рисунок 17 - Граф-схема очистки флеш-памяти
void flash_clear_fast(void)
{
    usart_puts("EEPROM fast clear start\r\n");
    uint16_t idx = 0;
    while(1)
    {
        uint16_t km, fuel;
        flash_read_record(idx, &km, &fuel);
        if (km == 0xFFFF && fuel == 0xFFFF) break;
        uint16_t addr = EEPROM_START_ADDR + idx*4;
        eeprom_write_byte(addr,0xFF);
        eeprom_write_byte(addr+1,0xFF);
        eeprom_write_byte(addr+2,0xFF);
        eeprom_write_byte(addr+3,0xFF);
        idx++;
    }
    usart_puts("EEPROM fast clear done\r\n");
}

// Рисунок 16 - Граф-схема чтения из флеш-памяти
void usart_dump_flash(void)
{
    usart_puts("FLASH DUMP:\r\n");
    uint16_t idx=0;
    while(1)
    {
        uint16_t km, fuel_x100;
        flash_read_record(idx, &km, &fuel_x100);
        if (km==0xFFFF && fuel_x100==0xFFFF) break;
        uint16_t fuel_int = fuel_x100/100;
        uint8_t fuel_frac = fuel_x100%100;
        char msg[50];
        snprintf(msg,sizeof(msg),"Rec %u: %u km, %u.%02u L/h\r\n",
                 idx, km, fuel_int, fuel_frac);
        usart_puts(msg);
        idx++;
    }
    usart_puts("END DUMP\r\n");
}
// Рисунок 15 - Граф-схема записи во внешнюю флеш-память
void flash_write_record(uint32_t total_distance_snapshot, uint16_t fuel_freq, uint16_t *record_index)
{
	uint16_t km_val = (uint16_t)(total_distance_snapshot / 1000UL);
	float fuel_lph = (float)fuel_freq * 0.034f;
	
	uint16_t addr = EEPROM_START_ADDR + (uint16_t)(*record_index) * 4;
	eeprom_write_u16(addr, km_val);
	eeprom_write_u16(addr + 2, (uint16_t)(fuel_lph * 100));
	
	uint16_t flow_int = (uint16_t)fuel_lph;
	uint8_t flow_frac = (uint8_t)((fuel_lph - flow_int) * 100);
	
	char uart_msg[64];
	snprintf(uart_msg, sizeof(uart_msg),
	"Flash write: rec %u -> %u km, %u.%02u L/h\r\n",
	(unsigned)*record_index,
	(unsigned)km_val,
	(unsigned)flow_int,
	(unsigned)flow_frac);
	usart_puts(uart_msg);
	
	(*record_index)++;
}

// Функции инициализации 
// Рисунок 3 - Граф-схема настройки портов ввода-вывода
void ports_init(void)
{
    DDRD &= ~(1<<PD2); PORTD |= (1<<PD2);
    DDRB &= ~(1<<PB0); PORTB |= (1<<PB0);
}
// Рисунок 11 - Граф-схема инициализации таймеров-счетчиков
void timers_init(void)
{
    TCCR1A = 0;
    TCCR1B = (1<<ICES1) | (1<<CS11);
    TIMSK |= (1<<TICIE1) | (1<<TOIE1);
    TCNT1 = 0;
    timer1_overflows = 0;
    last_capture_time = 0;
}

// Обработчики прерываний
// Рисунок 12 - Граф-схема вычисления пути (Прерывание INT0)
ISR(INT0_vect)
{
    if(total_distance_m < MAX_DISTANCE_M)
    {
	    total_distance_m++;
	    S_distance++;
	    if(S_distance>=KM_STORE_METERS)
	    {
		    write_flag=1;
		    S_distance=0;
	    }
    }
}

// Рисунок 13 - Граф-схема вычисления расхода топлива (прерывание TIMER1_CAPT)
ISR(TIMER1_CAPT_vect)
{
    uint16_t icr_value = ICR1;
    uint16_t overflows = timer1_overflows;
    uint32_t current_time = (uint32_t)overflows * 65536UL + icr_value;
    
    if (last_capture_time != 0) {
        uint32_t period_ticks = current_time - last_capture_time;
        
        if (period_ticks > 0) {
            uint32_t freq = 1000000UL / period_ticks;
            if (freq >= 1 && freq <= 500) {
                last_fuel_freq = (uint16_t)freq;
            } else if (freq > 500) {
                last_fuel_freq = 500;
            } else {
                last_fuel_freq = 1;
            }
        }
    }
    
    last_capture_time = current_time;
}

// TIMER1 OVF ISR - счетчик переполнений
ISR(TIMER1_OVF_vect)
{
    timer1_overflows++;
}

// USART RX ISR
ISR(USART_RXC_vect)
{
    char c = UDR;
    if(c=='r'||c=='R') read_memory_flag=1;
    if(c=='c'||c=='C') clear_memory_flag=1;
}

// Рисунок 13 -- Граф-схема вывода данных на ЖКИ
void display_update(void)
{
    char buf[17];
    lcd_cmd(0x01);
    _delay_ms(2);
    lcd_gotoxy(0,0);
	
    if(total_distance_m >= MAX_DISTANCE_M)
    {
	    snprintf(buf,sizeof(buf),"MAX:1000 km");
	    lcd_puts(buf);
	    lcd_gotoxy(0,1);
	    lcd_puts("RESET SYSTEM");
    }
    else
    {
	    uint32_t km = total_distance_m/1000UL;
	    uint16_t m_rem = total_distance_m%1000UL;
	    snprintf(buf,sizeof(buf),"KM:%lu M:%03u",km,m_rem);
	    lcd_puts(buf);
	    lcd_gotoxy(0,1);
	    float flow_lph = (float)last_fuel_freq * 0.034f;
	    uint16_t flow_int = (uint16_t)flow_lph;
	    uint8_t flow_frac = (uint8_t)((flow_lph - flow_int) * 100);
	    snprintf(buf,sizeof(buf),"F:%uHz %u.%02uL/h",last_fuel_freq,flow_int,flow_frac);
	    lcd_puts(buf);
    }
}

// Рисунок 2 - Обобщенная граф схема алгоритма
int main(void)
{
    cli();
    lcd_init();
    usart_init(F_CPU/16/9600 - 1);
    spi_init();
    ports_init();
    timers_init();
    MCUCR &= ~((1<<ISC01)|(1<<ISC00));
    MCUCR |= (1<<ISC01);
    GICR |= (1<<INT0);
    uint16_t record_index = find_next_free_record_index();
    lcd_cmd(0x01);
    lcd_puts("Init...");
    _delay_ms(200);
    usart_puts("System init OK\r\n");
    sei();
    
    char uart_msg[64];
    uint32_t total_distance_snapshot = 0;
    uint16_t display_counter = 0;
    uint16_t uart_counter = 0;
    
    while (1)
    {
        cli();
        total_distance_snapshot = total_distance_m;
        sei();
        
        display_counter++;
        if (display_counter >= 10) {
            display_counter = 0;
            display_update();
        }
        
        if (write_flag)
        {
            flash_write_record(total_distance_snapshot, last_fuel_freq, &record_index);
            write_flag = 0;
        }
        
        if (read_memory_flag)
        {
            cli();
            usart_dump_flash();
            read_memory_flag = 0;
            sei();
        }
        
        if (clear_memory_flag)
        {
            cli();
            flash_clear_fast();
            record_index = find_next_free_record_index();
            clear_memory_flag = 0;
            sei();
        }
        
        uart_counter++;
        if (uart_counter >= 10) {
            uart_counter = 0;
            
            float flow_lph = (float)last_fuel_freq * 0.034f;
            uint16_t flow_int = (uint16_t)flow_lph;
            uint8_t flow_frac = (uint8_t)((flow_lph - flow_int) * 100);
            snprintf(uart_msg, sizeof(uart_msg),
                     "DIST: %lu m, Fuel: %u.%02u L/h (Freq: %u Hz)\r\n",
                     (unsigned long)total_distance_snapshot,
                     flow_int, flow_frac,
                     last_fuel_freq);
            usart_puts(uart_msg);
        }
        
        _delay_ms(100);
    }
    return 0;
}