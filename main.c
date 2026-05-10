#include "MDR32F9Q2I.h" // Макроопределения для K1986BE92QI (MDR32F9Q2I)
#include "MDR32FxQI_rst_clk.h" // Drivers:RST_CLK
#include "MDR32FxQI_uart.h" // Drivers:UART

#include <stdio.h>
#include <string.h>

// Глобальная переменная для отсчёта миллисекунд
volatile uint32_t ms_ticks = 0;

// Макрос для включения/выключения отладочных сообщений
#define DEBUG_MODE 1 // 1 — отладка включена, 0 — выключена

#if DEBUG_MODE
#define DEBUG_PRINT(msg) send_string(msg)
#define DEBUG_PRINT_DEC(num) send_decimal(num)
#else
#define DEBUG_PRINT(msg)
#define DEBUG_PRINT_DEC(num)
#endif

// Макросы для управления светодиодами — упрощают код и делают его читаемее
#define LED_ON(led) LED_PORT->RXTX |= (1 << (led))
#define LED_OFF(led) LED_PORT->RXTX &= ~(1 << (led))

// Макросы для настройки UART и GPIO
#define UART_RX 0 // Номер вывода RX UART (PD0)
#define UART_TX 1 // Номер вывода TX UART (PD1)
#define PORT_UART MDR_UART2 // Используемый UART
#define PORT_UART_GPIO MDR_PORTD // Используемый порт для выводов UART
#define UART_IRQHandler UART2_IRQHandler // Используемый обработчик прерываний
#define UART_IRQn UART2_IRQn // Используемое прерывание

// Светодиоды на порту B (PB3, PB2, PB1, PB0)
#define LED_PORT MDR_PORTB // Порт светодиодов
#define LED_1 3 // PB3
#define LED_2 2 // PB2
#define LED_3 1 // PB1
#define LED_4 0 // PB0

// Глобальные переменные
volatile uint8_t led1_enabled = 0;
volatile uint8_t led2_enabled = 0;
volatile uint8_t led3_enabled = 0;
volatile uint8_t led4_enabled = 0;

volatile uint8_t uart_ready = 0;
volatile char uart_buffer[32];
volatile uint8_t buffer_index = 0;
volatile uint8_t uart_initialized = 0; // Флаг инициализации UART

// Прототипы функций
void UART_IRQHandler(void);
static void init_CPU(void);
static void init_UART(void);
static void init_GPIO(void);
void send_string(const char* str);
void show_menu(void);
void process_command(const char* cmd);
void update_leds(void);
void delay_ms(uint32_t ms);
void send_decimal(uint32_t num);
void send_char(char c);
uint8_t wait_for_enter(uint32_t timeout_ms);
void set_led_state(uint8_t led_num, uint8_t state);
void show_help(void);
void show_status(void);

void send_char(char c)
{
    while (PORT_UART->FR & UART_FR_TXFF);
    PORT_UART->DR = (uint32_t)c;
}

void send_string(const char* str)
{
    while (*str)
    {
        while (PORT_UART->FR & UART_FR_TXFF); // Ждём, пока буфер передатчика не будет готов
        PORT_UART->DR = *str++;
    }
}


/**
* Задержка на заданное количество миллисекунд.
* Использует глобальную переменную ms_ticks.
*  ms: время задержки в миллисекундах.
*/
void delay_ms(uint32_t ms)
{
    uint32_t start = ms_ticks;
    while ((ms_ticks - start) < ms);
}

/**
* Устанавливает состояние светодиода (включён/выключен).
*  led_num: номер светодиода (LED_1, LED_2 и т. д.).
*  state: 1 — включить, 0 — выключить.
*/
void set_led_state(uint8_t led_num, uint8_t state)
{
    if (state)
    {
        LED_ON(led_num);
    } else {
        LED_OFF(led_num);
    }
}


/**
* Ожидает нажатия Enter в течение заданного времени.
*  timeout_ms: время ожидания в миллисекундах.
* return: 1, если Enter обнаружен; 0, если таймаут.
*/
uint8_t wait_for_enter(uint32_t timeout_ms)
{
    uint32_t start_time = ms_ticks;
    uint32_t last_message_time = ms_ticks; // Время последней отправки сообщения
    const uint32_t message_interval = 5000; // Интервал сообщений — 5 секунд (в мс)

    send_string("System started. Waiting for terminal connection...\r\n");
    send_string("Please, press Enter within 30 seconds...\r\n");

    while ((ms_ticks - start_time) < timeout_ms)
    {
        // Проверяем, прошло ли 5 секунд с последнего сообщения
        if ((ms_ticks - last_message_time) >= message_interval) {
            uint32_t elapsed = ms_ticks - start_time;
            uint32_t remaining = timeout_ms - elapsed;
            uint32_t seconds_remaining = remaining / 1000;

            send_string("Time remaining: ");
            send_decimal(seconds_remaining);
            send_string(" seconds\r\n");
            send_string(" Please, press Enter...\r\n");

            last_message_time = ms_ticks; // Обновляем время последнего сообщения
        }

        // Отключаем прерывания на время проверки буфера
        NVIC_DisableIRQ(UART_IRQn);

        uint32_t check_start = ms_ticks;
        while ((ms_ticks - check_start) < 100) { // Проверяем буфер 100 мс
            if (!(PORT_UART->FR & UART_FR_RXFE)) { // Если данные есть
                uint8_t data = (uint8_t)(PORT_UART->DR & 0xFF);
                if (data == '\r' || data == '\n') { // Enter обнаружен
                    NVIC_EnableIRQ(UART_IRQn); // Включаем прерывания
                    return 1;
                }
            }
        } // Закрывающая скобка для внутреннего while

        NVIC_EnableIRQ(UART_IRQn); // Всегда включаем прерывания после проверки
        delay_ms(10); // Небольшая пауза для стабильности
    } // Закрывающая скобка для внешнего while

    return 0; // Таймаут истёк
}


void send_decimal(uint32_t num) {
    char buffer[12];
    int i = 0;

    if (num == 0) {
        send_char('0');
        return;
    }

    while (num > 0) {
        buffer[i++] = (num % 10) + '0';
        num /= 10;
    }

    for (int j = i - 1; j >= 0; j--) {
        send_char(buffer[j]);
    }
}

void show_menu(void) {
    send_string("\r\n=== LED CONTROL MENU ====\r\n");
    send_string("1. LED1 ON | 2. LED1 OFF\r\n");
    send_string("3. LED2 ON | 4. LED2 OFF\r\n");
    send_string("5. LED3 ON | 6. LED3 OFF\r\n");
    send_string("7. LED4 ON | 8. LED4 OFF\r\n");
    send_string("9. ALL ON  | A. ALL OFF\r\n");
    send_string("S. STATUS  | H. HELP\r\n");
    send_string("0. EXIT\r\n");
    send_string("=========================\r\n");
    send_string("> ");
}

void show_help(void) {
    send_string("\r\n===== HELP: Available Commands ======\r\n");
    send_string("> 1-2: Control LED1 (ON/OFF)\r\n");
    send_string("> 3-4: Control LED2 (ON/OFF)\r\n");
    send_string("> 5-6: Control LED3 (ON/OFF)\r\n");
    send_string("> 7-8: Control LED4 (ON/OFF)\r\n");
    send_string("> 9: Turn ALL LEDs ON\r\n");
    send_string("> A/a: Turn ALL LEDs OFF\r\n");
    send_string("> S/s: Show current LED status\r\n");
    send_string("> H/h: Show this help message\r\n");
    send_string("> 0: Exit menu (no effect)\r\n");
    send_string(" Press Enter after each command.\r\n");
    send_string(" Example: '1' + Enter -> LED1 ON\r\n");
    send_string(" Type 'H' or 'h' to return to this help.\r\n");
    send_string("====================================\r\n");
    send_string("> ");
}

void show_status(void) {
    char status_msg[64];
    sprintf(status_msg,
            "Status: LED1=%s, LED2=%s, LED3=%s, LED4=%s\r\n> ",
            led1_enabled ? "ON" : "OFF",
            led2_enabled ? "ON" : "OFF",
            led3_enabled ? "ON" : "OFF",
            led4_enabled ? "ON" : "OFF"
           );
    send_string(status_msg);
}

void process_command(const char* cmd) {
    if (cmd == NULL || *cmd == '\0')
    {
        send_string("Empty command. Type 'H' for help.\r\n> ");
        return;
    }

    char first_char = cmd[0];

    switch (first_char) {
    case '1':
        led1_enabled = 1;
        set_led_state(LED_1, 1);
        send_string("LED1: ON\r\n> ");
        break;
    case '2':
        led1_enabled = 0;
        set_led_state(LED_1, 0);
        send_string("LED1: OFF\r\n> ");
        break;
    case '3':
        led2_enabled = 1;
        set_led_state(LED_2, 1);
        send_string("LED2: ON\r\n> ");
        break;
    case '4':
        led2_enabled = 0;
        set_led_state(LED_2, 0);
        send_string("LED2: OFF\r\n> ");
        break;
    case '5':
        led3_enabled = 1;
        set_led_state(LED_3, 1);
        send_string("LED3: ON\r\n> ");
        break;
    case '6':
        led3_enabled = 0;
        set_led_state(LED_3, 0);
        send_string("LED3: OFF\r\n> ");
        break;
    case '7':
        led4_enabled = 1;
        set_led_state(LED_4, 1);
        send_string("LED4: ON\r\n> ");
        break;
    case '8':
        led4_enabled = 0;
        set_led_state(LED_4, 0);
        send_string("LED4: OFF\r\n> ");
        break;

    case '9': // Включить все светодиоды
        led1_enabled = led2_enabled = led3_enabled = led4_enabled = 1;
        LED_ON(LED_1);
        LED_ON(LED_2);
        LED_ON(LED_3);
        LED_ON(LED_4);
        send_string("ALL LEDs: ON\r\n> ");
        break;

    case 'A':
    case 'a': // Выключить все светодиоды
        led1_enabled = led2_enabled = led3_enabled = led4_enabled = 0;
        LED_OFF(LED_1);
        LED_OFF(LED_2);
        LED_OFF(LED_3);
        LED_OFF(LED_4);
        send_string("ALL LEDs: OFF\r\n> ");
        break;

    case 'S':
    case 's': // Показать статус
        show_status();
        break;

    case 'H':
    case 'h': // Показать справку
        show_help();
        break;

    case '0': // Выход
        send_string("Exiting menu...\r\n");
        show_menu();
        break;

    default: // Неизвестная команда
        send_string("Unknown command. Type 'H' for help.\r\n> ");
        break;
    }
}

void update_leds(void) {
// Обновляем состояние светодиодов на основе флагов
    if (led1_enabled) {
        LED_ON(LED_1);
    } else {
        LED_OFF(LED_1);
    }

    if (led2_enabled) {
        LED_ON(LED_2);
    } else {
        LED_OFF(LED_2);
    }

    if (led3_enabled) {
        LED_ON(LED_3);
    } else {
        LED_OFF(LED_3);
    }

    if (led4_enabled) {
        LED_ON(LED_4);
    } else {
        LED_OFF(LED_4);
    }
}

void UART_IRQHandler(void) {
    static uint8_t in_handler = 0; // Защита от рекурсивного вызова

    if (in_handler) return;
    in_handler = 1;

    uint8_t data;

    // Обработка ошибок UART
    if (PORT_UART->MIS & UART_IT_OE) { // Overflow error
        PORT_UART->ICR = UART_ICR_OEIC;
        send_string("\r\nUART error: Overflow!\r\n");
    }
    if (PORT_UART->MIS & UART_IT_BE) { // Break error
        PORT_UART->ICR = UART_ICR_BEIC;
        send_string("\r\nUART error: Break!\r\n");
    }
    if (PORT_UART->MIS & UART_IT_PE) { // Parity error
        PORT_UART->ICR = UART_ICR_PEIC;
        send_string("\r\nUART error: Parity!\r\n");
    }
    if (PORT_UART->MIS & UART_IT_FE) { // Framing error
        PORT_UART->ICR = UART_ICR_FEIC;
        send_string("\r\nUART error: Framing!\r\n");
    }

    // Проверка наличия данных в буфере приёма
    if (PORT_UART->MIS & UART_MIS_RXMIS) {
        PORT_UART->ICR = UART_ICR_RXIC; // Сбрасываем флаг прерывания
        data = (uint8_t)(PORT_UART->DR & 0xFF); // Читаем байт из регистра данных

        // Защита от переполнения буфера
        if (buffer_index >= 31) {
            buffer_index = 0;
            send_string("\r\nBuffer overflow! Clearing...\r\n");
        }

        if (data == '\r' || data == '\n') {
            // Обнаружен Enter — завершаем команду
            if (buffer_index > 0) {
                uart_buffer[buffer_index] = '\0'; // Завершаем строку нулём
                if (uart_ready) {
                    process_command((const char*)uart_buffer); // Обрабатываем команду
                }
                buffer_index = 0; // Очищаем буфер
            } else {
                // Пустая команда
                if (uart_ready) {
                    send_string("> ");
                }
            }
        } else if (buffer_index < 31) {
            // Добавляем символ в буфер, если есть место
            uart_buffer[buffer_index++] = data;
        }
    }

    in_handler = 0; // Разрешаем следующий вызов обработчика
}

// Обработчик прерывания SysTick — увеличивает счётчик каждый миллисекунда
void SysTick_Handler(void) {
    ms_ticks++;
}

static void init_CPU(void) {
    // Включаем тактирование от кварца 8 МГц. Умножители и делители не используем.
    // Тактовая частота CPU — 8 МГц
    MDR_RST_CLK->HS_CONTROL = 0x01; // Вкл. HSE, внешний кварц (8 МГц)
    MDR_RST_CLK->CPU_CLOCK |= (2 << 0); // Источник для CPU_C1 = HSE
    MDR_RST_CLK->CPU_CLOCK |= (1 << 8); // Источник для HCLK = CPU_C3
}

static void init_GPIO(void) {
    // Разрешение тактирования порта B
    MDR_RST_CLK->PER_CLOCK |= (1 << 22);

    // Настройка пинов светодиодов как выходов
    LED_PORT->OE |= ((1 << LED_1) | (1 << LED_2) |
                     (1 << LED_3) | (1 << LED_4));

    // Цифровой режим
    LED_PORT->ANALOG |= ((1 << LED_1) | (1 << LED_2) |
                   (1 << LED_3) | (1 << LED_4));

    // Высокая скорость
    LED_PORT->PWR |= ((3 << (LED_1 * 2)) | (3 << (LED_2 * 2)) |
                 (3 << (LED_3 * 2)) | (3 << (LED_4 * 2)));

    // GPIO функция (явная очистка)
    LED_PORT->FUNC &= ~((1U << LED_1) | (1U << LED_2) |
                (1U << LED_3) | (1U << LED_4));

    // Отключаем подтяжку к нулю и питанию (полная очистка регистра PULL)
    LED_PORT->PULL = 0;

    // Отключаем фильтр
    LED_PORT->GFEN &= ~((1U << LED_1) | (1U << LED_2) |
               (1U << LED_3) | (1U << LED_4));

    // Отключаем режим открытого стока
    LED_PORT->PD &= ~((1U << LED_1) | (1U << LED_2) |
             (1U << LED_3) | (1U << LED_4));
}


static void init_UART(void) {
    // Разрешение тактирования UART2 и порта D
    MDR_RST_CLK->PER_CLOCK |= (1 << 7); // UART2
    MDR_RST_CLK->PER_CLOCK |= (1 << 24); // Порт D

    // Настройка пинов PD0 (RX) и PD1 (TX)
    PORT_UART_GPIO->FUNC |= (2 << (UART_RX * 2)); // Альтернативная функция для RX
    PORT_UART_GPIO->ANALOG |= (1 << UART_RX); // Цифровой режим для RX

    PORT_UART_GPIO->FUNC |= (2 << (UART_TX * 2)); // Альтернативная функция для TX
    PORT_UART_GPIO->ANALOG |= (1 << UART_TX); // Цифровой режим для TX
    PORT_UART_GPIO->PWR |= (3 << (UART_TX * 2)); // Высокая скорость для TX

    // Тактирование UART
    MDR_RST_CLK->UART_CLOCK = (0 << 8u) | (1 << 25u); // Включаем UART2

    // Параметры UART: 115200, 8N1
    PORT_UART->IBRD = 4; // Integer Baud Rate Divisor
    PORT_UART->FBRD = 22; // Fractional Baud Rate Divisor
    PORT_UART->LCR_H = (3 << 5); // 8 бит, 1 стоп‑бит, без чётности

    // Включение UART, передатчика и приёмника
    PORT_UART->CR = (1 << 0) | (1 << 8) | (1 << 9); // UARTEN, TXE, RXE

    // Разрешаем прерывание по приёму
    PORT_UART->IMSC |= (1 << 4);

    // Включаем прерывание UART2 в NVIC
    NVIC_EnableIRQ(UART_IRQn);

    uart_initialized = 1; // Устанавливаем флаг успешной инициализации
}

int main(void)
{
    init_CPU();
    init_UART();

    // Проверка инициализации UART
    if (!uart_initialized) {
        send_string("\r\nUART not initialized! Check hardware.\r\n");
        while (1); // Зависание при ошибке
    }

    init_GPIO();

    // Настройка SysTick для отсчёта миллисекунд
    if (SysTick_Config(SystemCoreClock / 1000)) {
        send_string("\r\nSysTick initialization failed!\r\n");
        while (1);
    }

    send_string("System started. Waiting for terminal connection...\r\n");
    send_string("Please, press Enter within 30 seconds...\r\n");

    // Ожидание подключения терминала (30 секунд)
    if (wait_for_enter(30000)) {
        send_string("\r\nTerminal connected!\r\n");
        show_menu();
        uart_ready = 1;
    } else {
        send_string("\r\nTimeout: no input detected. Exiting...\r\n");
        while (1);
    }

    // Основной цикл обработки команд
    while (1) {
        delay_ms(10); // Небольшая пауза для стабильности
    }
}