# FPGA-Based Room Monitoring System

An embedded room monitoring system built on the Digilent Zybo Z7-10 (Zynq-7000). The project combines FPGA hardware and embedded C software to monitor temperature and ambient light, display readings in real time, and provide configurable environmental alerts.

## Project Demonstration

Watch the Zybo Z7-10 room monitoring system in action in this 5-minute hardware demonstration.

**[Watch the video demonstration](https://drive.google.com/file/d/1Js26lDlrhBgXy4dhcRsdaOmqaWEKtcxu/view?usp=drive_link)**

## Features

- Real-time temperature and ambient light monitoring
- OLED display for sensor readings and system status
- User-adjustable temperature and light thresholds
- Onboard LED alerts for high temperature and low light
- Celsius/Fahrenheit display switching
- Minimum and maximum temperature tracking with reset functionality
- Ambient light averaging and temperature history display
- Onboard push-button navigation and configuration

## Hardware and Software

| Component | Purpose |
| --- | --- |
| Digilent Zybo Z7-10 | Zynq-7000 processing system and programmable logic |
| Pmod TMP3 | Temperature sensing via I2C |
| Pmod ALS | Ambient light sensing |
| Pmod OLED | SPI display (128 × 32 pixels) |
| Onboard buttons and LEDs | User input and environmental alerts |
| Xilinx Vivado 2021.1 | Hardware design, synthesis, implementation and bitstream generation |
| Xilinx Vitis 2021.1 | Embedded C application development |
| Verilog and C | Hardware logic and application software |

## System Architecture

```mermaid
flowchart TD
    T[Pmod TMP3] --> PL[FPGA peripheral interfaces]
    L[Pmod ALS] --> PL
    PL <-->|AXI GPIO| PS[Zynq processing system - C application]
    B[Push buttons] --> PS
    PS --> A[LED alerts]
    PL --> O[Pmod OLED]
```

The design uses the Zynq processing system and programmable logic, with AXI GPIO supporting communication between the embedded application and hardware interfaces. The application processes sensor readings, maintains monitoring statistics, evaluates thresholds and updates the display and alert indicators.

## Getting Started

### Prerequisites

- Zybo Z7-10 board and the listed Pmod peripherals
- Vivado and Vitis 2021.1 with Zynq-7000 device support
- Digilent Zybo Z7 board files
- USB programming connection or a configured SD-card boot workflow

### Build and Run

1. Clone or download this repository.
2. Open the Vivado project, or recreate the hardware design using the included design sources and constraints.
3. Verify the target board, Pmod pin assignments and peripheral connections against the XDC constraints and board documentation.
4. Validate the block design, generate the HDL wrapper if needed, and run synthesis and implementation.
5. Generate the bitstream and export the hardware platform (XSA), including the bitstream.
6. In Vitis, create or open the platform and embedded C application using the exported hardware specification.
7. Build the application and program the board using the appropriate JTAG or SD-card boot workflow.
8. Verify sensor readings, OLED output, button controls and LED alerts on the hardware.

## Operation

The main display presents environmental readings. Onboard buttons allow the user to navigate monitoring views, adjust alert thresholds and switch temperature units. The system tracks minimum and maximum temperatures and averages ambient light readings. When a configured threshold is crossed, the corresponding LED provides a visual warning.

## Engineering Highlights

- Hardware/software integration using the Zynq-7000 architecture and AXI GPIO
- Digital peripheral communication and SPI OLED display control
- Verilog hardware design and embedded C development
- Board-level pin mapping, debugging and functional validation
- Real-time sensor processing and configurable alert logic

## Validation

Temperature sensing, ambient light sensing, OLED output and threshold-based LED warnings were verified on the physical Zybo Z7-10 board.

## Author

Sanjeev Dudi — Electrical and Computer Engineering, Rutgers University

Developed as an Embedded Systems course project.
