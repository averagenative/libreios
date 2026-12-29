# gtk-accessibility

## ADDED Requirements

### Requirement: VoiceOver

VoiceOver SHALL find each control and text of the window, with its name, role, value and state, and SHALL be able to use it.

#### Scenario: Read

- **WHEN** the person moves through the demo's window with VoiceOver
- **THEN** each control is read once, in the order of the screen

#### Scenario: Use

- **WHEN** the person double-taps a focused switch
- **THEN** it changes, and VoiceOver says the new value

#### Scenario: Type

- **WHEN** the person edits a text entry with VoiceOver
- **THEN** the typed letters and the cursor's place are spoken

### Requirement: Larger text

Text SHALL follow the text size of the iPhone.

#### Scenario: Largest standard size

- **WHEN** the person sets the largest standard text size
- **THEN** the demo's text grows, and all controls can still be reached

### Requirement: No cost when off

An app SHALL start and draw as fast as without VoiceOver support while VoiceOver is off.

#### Scenario: Off

- **WHEN** VoiceOver is off
- **THEN** the start of the demo is not slower by more than 5%
