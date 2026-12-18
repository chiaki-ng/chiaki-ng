// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_GUI_BUTTONCOMBO_H
#define CHIAKI_GUI_BUTTONCOMBO_H

#include <stdbool.h>
#include <stdint.h>

#include <chiaki/controller.h>

static inline uint64_t chiaki_button_combo_add_button(uint64_t mask, uint32_t button)
{
	return mask | button;
}

static inline uint64_t chiaki_button_combo_input_mask(uint32_t buttons, uint8_t l2_state, uint8_t r2_state)
{
	uint64_t mask = buttons;
	if(l2_state > 10)
		mask |= CHIAKI_CONTROLLER_ANALOG_BUTTON_L2;
	if(r2_state > 10)
		mask |= CHIAKI_CONTROLLER_ANALOG_BUTTON_R2;
	return mask;
}

static inline bool chiaki_button_combo_apply(uint64_t buttons, uint64_t mask, uint64_t emitted_button, uint64_t *result)
{
	if (!mask || !emitted_button || (buttons & mask) != mask)
		return false;

	*result = (buttons & ~mask) | emitted_button;
	return true;
}

typedef struct chiaki_button_combo_update_result_t
{
	uint64_t outgoing_buttons;
	uint64_t reserved_buttons;
	uint64_t released_buttons;
	uint64_t fired_inputs;
} ChiakiButtonComboUpdateResult;

static inline ChiakiButtonComboUpdateResult chiaki_button_combo_update(
		uint64_t buttons, const uint64_t *masks, const uint64_t *emitted_buttons, size_t count,
		uint64_t *pending_inputs, uint64_t *consumed_inputs)
{
	ChiakiButtonComboUpdateResult result = {0};
	uint64_t fired_outputs = 0;
	for(size_t i = 0; i < count; i++)
	{
		if(!masks[i] || !emitted_buttons[i])
			continue;
		result.reserved_buttons |= masks[i];
		uint64_t combo_output;
		if(chiaki_button_combo_apply(buttons, masks[i], emitted_buttons[i], &combo_output))
		{
			result.fired_inputs |= masks[i];
			fired_outputs |= emitted_buttons[i];
		}
	}

	result.released_buttons = *pending_inputs & ~buttons & ~*consumed_inputs;
	*pending_inputs &= buttons;
	*pending_inputs &= ~result.fired_inputs;
	*consumed_inputs = (*consumed_inputs | result.fired_inputs) & buttons;
	*pending_inputs |= buttons & result.reserved_buttons & ~*consumed_inputs;
	result.outgoing_buttons = (buttons & ~result.reserved_buttons) | fired_outputs;
	return result;
}

#endif
