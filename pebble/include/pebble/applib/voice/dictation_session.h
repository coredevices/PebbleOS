/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/dictation.h>

//! @file voice/dictation_session.h
//! Defines the interface to the dictation session API
//! @addtogroup Microphone
//! @{
//!   @addtogroup DictationSession Dictation Session
//! \brief A dictation session allows the retrieval of a voice transcription from the Pebble
//! smartwatch's speech recognition provider via the same user interface used by the Pebble OS for
//! notifications.
//!
//! Starting a session will spawn the UI and upon user confirmation (unless this is disabled), the
//! result of the session as well as the transcription text will be returned via callback. If user
//! confirmation is disabled the first transcription result will be passed back via the callback.
//!
//! A dictation session must be created before use (see \ref dictation_session_create) and can
//! be reused for however many dictations are required, using \ref dictation_session_start. A
//! session can be aborted mid-flow by calling \ref dictation_session_stop.
//!
//! If these calls are made on a platform that does not support voice dictation,
//! \ref dictation_session_create will return NULL and the other calls will do nothing.
//!   @{

// convenient macros to distinguish between mic and no mic.
#if defined(PBL_MICROPHONE)

//! Convenience macro to switch between two expressions depending on mic support.
//! On platforms with a mic the first expression will be chosen, the second otherwise.
#define PBL_IF_MICROPHONE_ELSE(if_true, if_false) (if_true)

#else

//! Convenience macro to switch between two expressions depending on mic support.
//! On platforms with a mic the first expression will be chosen, the second otherwise.
#define PBL_IF_MICROPHONE_ELSE(if_true, if_false) (if_false)
#endif

//!   @} // end addtogroup DictationSession
//! @} // end addtogroup Microphone
