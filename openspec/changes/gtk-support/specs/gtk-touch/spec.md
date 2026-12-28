# gtk-touch

## ADDED Requirements

### Requirement: Touches

Each finger SHALL reach GTK as its own touch sequence from a touchscreen.

#### Scenario: Tap

- **WHEN** the person taps a button
- **THEN** it is clicked once

#### Scenario: Two fingers

- **WHEN** two fingers touch a drawing area
- **THEN** the program sees two sequences

#### Scenario: Interrupted

- **WHEN** a call or a system gesture interrupts a touch
- **THEN** the sequence is cancelled and no button is clicked

### Requirement: Scrolling

One finger SHALL scroll a list or text, and a flick SHALL go on and slow down.

#### Scenario: Flick

- **WHEN** the person flicks a list
- **THEN** it goes on after the finger is lifted and then stops

#### Scenario: Scroll from a button

- **WHEN** a drag starts on a button in a list
- **THEN** the list scrolls and the button is not clicked

### Requirement: Long press and pinch

A long press SHALL open the context menu, and a pinch SHALL reach GTK's zoom gesture.

#### Scenario: Text menu

- **WHEN** the person holds a finger on a text field
- **THEN** the menu with Paste appears

### Requirement: Mouse and trackpad

A connected mouse or trackpad SHALL act as a pointer, with hover, right click and scrolling.

#### Scenario: Right click

- **WHEN** the person right-clicks a text field
- **THEN** its context menu opens at the pointer
