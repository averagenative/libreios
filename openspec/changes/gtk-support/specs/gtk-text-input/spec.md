# gtk-text-input

## ADDED Requirements

### Requirement: On-screen keyboard

The keyboard SHALL appear when an editable text widget gets the focus and go away when it loses it.

#### Scenario: Tap a field

- **WHEN** the person taps a text entry
- **THEN** the keyboard appears and typed letters go into the entry

#### Scenario: Leave

- **WHEN** the focus goes to a button
- **THEN** the keyboard goes away

### Requirement: Text stays in sight

The part of the window that GTK uses SHALL end above the keyboard.

#### Scenario: Field at the bottom

- **WHEN** the person taps an entry at the bottom of a scrolled page
- **THEN** the entry is visible above the keyboard

### Requirement: Fitting keyboard

The keyboard SHALL follow the field's purpose and hints.

#### Scenario: Number

- **WHEN** an entry has the purpose of digits
- **THEN** the number keyboard appears

#### Scenario: Password

- **WHEN** an entry is for a password
- **THEN** its text is not learned, suggested or corrected

### Requirement: Autocorrect and suggestions

Corrections, suggestions and dictation SHALL replace the right text in the widget.

#### Scenario: Correction

- **WHEN** the person types a word that iOS corrects and then a space
- **THEN** the widget has the corrected word once, followed by the space

#### Scenario: Moved cursor

- **WHEN** the person moves the cursor into an earlier word and types
- **THEN** the letters go to the cursor

### Requirement: Languages with composed text

Text that is being composed SHALL be shown in place and marked until it is accepted.

#### Scenario: Japanese

- **WHEN** the person types with the Japanese keyboard and picks a candidate
- **THEN** the underlined text is replaced by the candidate

### Requirement: Hardware keyboard

A connected keyboard SHALL type, and SHALL reach the shortcuts of the program with their modifiers.

#### Scenario: Shortcut

- **WHEN** the person presses Control and Q in an app with that shortcut
- **THEN** its action runs once

#### Scenario: Layout

- **WHEN** the keyboard has a German layout
- **THEN** the keys give the letters of that layout
