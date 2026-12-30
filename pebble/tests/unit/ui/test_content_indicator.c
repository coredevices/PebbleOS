/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/buffer.h>

#include <pbl_test.h>
#include <pebble/graphics/ui/content_indicator.h>
#include <pebble/graphics/ui/content_indicator_private.h>

// Fakes
////////////////////////////////////

#include <fake_app_timer.h>
#include <fake_content_indicator.h>

// Stubs
////////////////////////////////////

extern void prv_content_indicator_update_proc(Layer *layer, GContext *ctx);

// Helpers
////////////////////////////////////

static Layer s_content_indicator_dummy_layer;
static LayerUpdateProc s_content_indicator_dummy_layer_update_proc;

ContentIndicatorConfig helper_get_dummy_config(void) {
  return (ContentIndicatorConfig){
    .layer = &s_content_indicator_dummy_layer,
    .times_out = false,
    .alignment = GAlignLeft,
    .colors = {.foreground = GColorGreen, .background = GColorRed}
  };
}

void helper_check_buffer_for_content_indicator(size_t index, ContentIndicator *content_indicator) {
  ContentIndicatorsBuffer *content_indicators_buffer = content_indicator_get_current_buffer();
  struct pbl_buffer *buffer = &content_indicators_buffer->buffer;
  ContentIndicator **content_indicators = (ContentIndicator **)buffer->data;
  pbl_test_assert_ptr_eq(content_indicators[index], content_indicator);
}

void helper_check_configs_for_equality(ContentIndicatorConfig a, ContentIndicatorConfig b) {
  pbl_test_assert_ptr_eq(a.layer, b.layer);
  pbl_test_assert_eq((bool)(a.times_out), (bool)(b.times_out));
  pbl_test_assert(a.alignment == b.alignment);
  pbl_test_assert(a.colors.foreground.argb == b.colors.foreground.argb);
  pbl_test_assert(a.colors.background.argb == b.colors.background.argb);
}

// Setup
/////////////////////////////////

PBL_TEST_SETUP(content_indicator) {
  // Initialize the static buffer of content indicators
  content_indicator_init_buffer(content_indicator_get_current_buffer());
  // Reset the dummy layer's fields
  memset(&s_content_indicator_dummy_layer, 0, sizeof(Layer));
}

PBL_TEST_TEARDOWN(content_indicator) {
}

// Tests
////////////////////////////////////

PBL_TEST(content_indicator, create_should_add_to_buffer) {
  ContentIndicator *content_indicator;
  for (size_t i = 0; i < CONTENT_INDICATOR_BUFFER_SIZE; i++) {
    content_indicator = content_indicator_create();
    pbl_test_assert(content_indicator);
    helper_check_buffer_for_content_indicator(i, content_indicator);
  }

  // Creating more content indicators than the buffer can hold should return NULL
  pbl_test_assert_ptr_eq(content_indicator_create(), nullptr);
}

PBL_TEST(content_indicator, init_should_add_to_buffer) {
  ContentIndicator content_indicator;
  for (size_t i = 0; i < CONTENT_INDICATOR_BUFFER_SIZE; i++) {
    content_indicator_init(&content_indicator);
    helper_check_buffer_for_content_indicator(i, &content_indicator);
  }

  // Initializing more content indicators than the buffer can hold should assert
  pbl_test_assert_panic(content_indicator_init(&content_indicator));
}

PBL_TEST(content_indicator, deinit_should_remove_from_buffer) {
  ContentIndicatorsBuffer *content_indicators_buffer = content_indicator_get_current_buffer();
  struct pbl_buffer *buffer = &content_indicators_buffer->buffer;

  ContentIndicator content_indicator;
  size_t bytes_written = 0;
  for (size_t i = 0; i < CONTENT_INDICATOR_BUFFER_SIZE; i++) {
    content_indicator_init(&content_indicator);
    bytes_written += sizeof(ContentIndicator *);
    pbl_test_assert_eq(buffer->bytes_written, bytes_written);
  }

  for (size_t i = 0; i < CONTENT_INDICATOR_BUFFER_SIZE; i++) {
    content_indicator_deinit(&content_indicator);
    bytes_written -= sizeof(ContentIndicator *);
    pbl_test_assert_eq(buffer->bytes_written, bytes_written);
  }
}

PBL_TEST(content_indicator, configuring_should_configure) {
  ContentIndicator content_indicator;
  content_indicator_init(&content_indicator);
  ContentIndicatorDirectionData *direction_data = content_indicator.direction_data;

  // Test setting a dummy configuration for a direction
  const ContentIndicatorConfig dummy_config = helper_get_dummy_config();
  const ContentIndicatorDirection direction = ContentIndicatorDirectionUp;
  dummy_config.layer->update_proc = s_content_indicator_dummy_layer_update_proc;
  pbl_test_assert(
      content_indicator_configure_direction(&content_indicator, direction, &dummy_config));
  helper_check_configs_for_equality(dummy_config, direction_data[direction].config);
  // Should save a reference to the config layer's update proc
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc, direction_data->original_update_proc);
  pbl_test_assert_ptr_eq(direction_data->original_update_proc,
                         s_content_indicator_dummy_layer_update_proc);
}

PBL_TEST(content_indicator, configuring_different_directions_with_same_layer_should_fail) {
  ContentIndicator content_indicator;
  content_indicator_init(&content_indicator);

  // Setting a dummy configuration for a direction should return true
  const ContentIndicatorConfig dummy_config = helper_get_dummy_config();
  dummy_config.layer->update_proc = s_content_indicator_dummy_layer_update_proc;
  pbl_test_assert(content_indicator_configure_direction(
      &content_indicator, ContentIndicatorDirectionUp, &dummy_config));

  // Using the same dummy configuration (which has the same layer) to configure a different
  // direction should fail
  pbl_test_assert(!content_indicator_configure_direction(
      &content_indicator, ContentIndicatorDirectionDown, &dummy_config));
}

PBL_TEST(content_indicator, setting_content_available_should_update_layer_update_proc) {
  ContentIndicator content_indicator;
  content_indicator_init(&content_indicator);
  ContentIndicatorDirectionData *direction_data = content_indicator.direction_data;

  const ContentIndicatorConfig dummy_config = helper_get_dummy_config();
  const ContentIndicatorDirection direction = ContentIndicatorDirectionUp;
  dummy_config.layer->update_proc = s_content_indicator_dummy_layer_update_proc;
  pbl_test_assert(
      content_indicator_configure_direction(&content_indicator, direction, &dummy_config));
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc, direction_data->original_update_proc);
  pbl_test_assert_ptr_eq(direction_data->original_update_proc,
                         s_content_indicator_dummy_layer_update_proc);

  // Setting content available should switch the layer's update proc to draw an arrow
  content_indicator_set_content_available(&content_indicator, direction, true);
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc, prv_content_indicator_update_proc);

  // Setting content unavailable should revert the layer's update proc
  content_indicator_set_content_available(&content_indicator, direction, false);
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc, direction_data->original_update_proc);
  pbl_test_assert_ptr_eq(direction_data->original_update_proc,
                         s_content_indicator_dummy_layer_update_proc);
}

PBL_TEST(content_indicator, creating_for_scroll_layer) {
  ScrollLayer scroll_layer;
  ContentIndicator *content_indicator =
      content_indicator_get_or_create_for_scroll_layer(&scroll_layer);
  pbl_test_assert(content_indicator);
  // Should save a reference to the scroll layer
  pbl_test_assert_ptr_eq(content_indicator->scroll_layer, &scroll_layer);

  // Should retrieve the same content indicator with the same scroll layer
  ContentIndicator *content_indicator2 =
      content_indicator_get_or_create_for_scroll_layer(&scroll_layer);
  pbl_test_assert(content_indicator2);
  // Should save a reference to the scroll layer
  pbl_test_assert_ptr_eq(content_indicator2->scroll_layer, &scroll_layer);
  pbl_test_assert_ptr_eq(content_indicator2, content_indicator);

  // Should retrieve a different content indicator for a different scroll layer
  ScrollLayer scroll_layer2;
  ContentIndicator *content_indicator3 =
      content_indicator_get_or_create_for_scroll_layer(&scroll_layer2);
  pbl_test_assert(content_indicator3);
  // Should save a reference to the scroll layer
  pbl_test_assert_ptr_eq(content_indicator3->scroll_layer, &scroll_layer2);
  pbl_test_assert(content_indicator3 != content_indicator);
}

PBL_TEST(content_indicator, should_only_be_created_for_scroll_layer_upon_client_access) {
  ContentIndicatorsBuffer *content_indicators_buffer = content_indicator_get_current_buffer();
  struct pbl_buffer *buffer = &content_indicators_buffer->buffer;
  // At the start of the test, the buffer should be empty
  pbl_test_assert_eq(buffer->bytes_written, 0);

  ScrollLayer scroll_layer;
  // Trying to access the ContentIndicator for this ScrollLayer should return NULL because we
  // haven't tried to access it as the client yet
  pbl_test_assert_ptr_eq(content_indicator_get_for_scroll_layer(&scroll_layer), nullptr);
  // And the buffer should still be empty
  pbl_test_assert_eq(buffer->bytes_written, 0);

  // Now we try to access it as the client, which should actually create the ContentIndicator
  ContentIndicator *content_indicator =
      content_indicator_get_or_create_for_scroll_layer(&scroll_layer);
  pbl_test_assert(content_indicator);
  // The ContentIndicator should have a reference to the ScrollLayer
  pbl_test_assert_ptr_eq(content_indicator->scroll_layer, &scroll_layer);
  // The buffer should now hold the newly created ContentIndicator
  pbl_test_assert(buffer->bytes_written == sizeof(ContentIndicator *));

  // Finally, calling content_indicator_get_for_scroll_layer() again should return the same
  // ContentIndicator
  ContentIndicator *content_indicator2 = content_indicator_get_for_scroll_layer(&scroll_layer);
  pbl_test_assert(content_indicator2);
  pbl_test_assert_ptr_eq(content_indicator2, content_indicator);
  // The buffer should still only hold the single ContentIndicator
  pbl_test_assert(buffer->bytes_written == sizeof(ContentIndicator *));
}

PBL_TEST(content_indicator, pass_null_config_to_reset_direction_data) {
  ContentIndicator content_indicator;
  content_indicator_init(&content_indicator);
  ContentIndicatorDirectionData *direction_data = content_indicator.direction_data;

  const ContentIndicatorConfig dummy_config = helper_get_dummy_config();
  const ContentIndicatorDirection direction = ContentIndicatorDirectionUp;
  dummy_config.layer->update_proc = s_content_indicator_dummy_layer_update_proc;

  pbl_test_assert(
      content_indicator_configure_direction(&content_indicator, direction, &dummy_config));
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc, direction_data->original_update_proc);
  pbl_test_assert_ptr_eq(direction_data->original_update_proc,
                         s_content_indicator_dummy_layer_update_proc);

  // Setting content available should switch the layer's update proc
  content_indicator_set_content_available(&content_indicator, direction, true);
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc, prv_content_indicator_update_proc);

  // Direction data should be emptied and layer's update proc should return to original when NULL
  // config is passed
  pbl_test_assert(content_indicator_configure_direction(&content_indicator, direction, nullptr));
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc,
                         s_content_indicator_dummy_layer_update_proc);
  pbl_test_assert(!direction_data[direction].config.layer);

  // Setting content available should not change layer update proc without reconfiguring.
  content_indicator_set_content_available(&content_indicator, direction, true);
  pbl_test_assert_ptr_eq(dummy_config.layer->update_proc,
                         s_content_indicator_dummy_layer_update_proc);
}

PBL_TEST(content_indicator, re_configure_direction) {
  ContentIndicator content_indicator;
  content_indicator_init(&content_indicator);

  const ContentIndicatorConfig dummy_config = helper_get_dummy_config();
  const ContentIndicatorDirection up = ContentIndicatorDirectionUp;
  const ContentIndicatorDirection down = ContentIndicatorDirectionDown;

  pbl_test_assert(content_indicator_configure_direction(&content_indicator, up, &dummy_config));

  // re-configure with the same direction, should be a success
  pbl_test_assert(content_indicator_configure_direction(&content_indicator, up, &dummy_config));

  // re-configure with a different same direction, should fail
  pbl_test_assert(!content_indicator_configure_direction(&content_indicator, down, &dummy_config));
}
