/**
* =============================================================================
* Source Python
* Copyright (C) 2026 Source Python Development Team.  All rights reserved.
* =============================================================================
*
* This program is free software; you can redistribute it and/or modify it under
* the terms of the GNU General Public License, version 3.0, as published by the
* Free Software Foundation.
*
* This program is distributed in the hope that it will be useful, but WITHOUT
* ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
* FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
* details.
*
* You should have received a copy of the GNU General Public License along with
* this program.  If not, see <http://www.gnu.org/licenses/>.
*
* As a special exception, the Source Python Team gives you permission
* to link the code of this program (as well as its derivative works) to
* "Half-Life 2," the "Source Engine," and any Game MODs that run on software
* by the Valve Corporation.  You must obey the GNU General Public License in
* all respects for all other code used.  Additionally, the Source.Python
* Development Team grants this exception to all derivative works.
*/

//-----------------------------------------------------------------------------
// Includes.
//-----------------------------------------------------------------------------
#include <vector>

#include "messages_hooks.h"
#include "hook.h"
#include "modules/memory/memory_function.h"
#include "modules/memory/memory_hooks.h"
#include "modules/memory/memory_pointer.h"
#include "modules/memory/memory_utilities.h"
#include "utilities/wrap_macros.h"


//-----------------------------------------------------------------------------
// Global variables.
//-----------------------------------------------------------------------------
// By message index: the number of listener managers with listeners.
static std::vector<int> s_vecHookCounts;

#ifndef USE_PROTOBUF
// The bitbuffer message being written, if its type is hooked: UserMessageBegin replaced its
// recipient filter and MessageEnd passes it to messages.hooks.
static bool s_bHookedMessage = false;
static int s_iHookedMessageIndex = -1;
static uintptr_t s_ulHookedMessageBuffer = 0;
#endif


//-----------------------------------------------------------------------------
// Hook counts.
//-----------------------------------------------------------------------------
static void CheckMessageIndex(int iIndex)
{
	if (iIndex < 0)
		BOOST_RAISE_EXCEPTION(PyExc_ValueError, "Invalid user message index: %d.", iIndex);
}

void AddUserMessageHook(int iIndex)
{
	CheckMessageIndex(iIndex);
	if (iIndex >= (int) s_vecHookCounts.size())
		s_vecHookCounts.resize(iIndex + 1, 0);

	s_vecHookCounts[iIndex]++;
}

void RemoveUserMessageHook(int iIndex)
{
	CheckMessageIndex(iIndex);
	if (iIndex >= (int) s_vecHookCounts.size() || s_vecHookCounts[iIndex] <= 0)
		BOOST_RAISE_EXCEPTION(PyExc_ValueError, "User message %d isn't hooked.", iIndex);

	s_vecHookCounts[iIndex]--;
}

int GetUserMessageHookCount(int iIndex)
{
	if (iIndex < 0 || iIndex >= (int) s_vecHookCounts.size())
		return 0;

	return s_vecHookCounts[iIndex];
}

static inline bool IsUserMessageHooked(int iIndex)
{
	return iIndex >= 0 && iIndex < (int) s_vecHookCounts.size() && s_vecHookCounts[iIndex] > 0;
}

// The messages.hooks function that handles the hooked messages. Looked up on every call (only
// for hooked messages), so a test can wrap it.
static object GetHooksFunction(const char* szName)
{
	static object hooks = import("messages.hooks");
	return hooks.attr(szName);
}

static CFunction* ExtractHookableFunction(object oFunction)
{
	CFunction* pFunction = extract<CFunction*>(oFunction);
	if (!pFunction->IsHookable())
		BOOST_RAISE_EXCEPTION(PyExc_ValueError, "Function is not hookable.");

	return pFunction;
}


#ifdef USE_PROTOBUF
//-----------------------------------------------------------------------------
// void IVEngineServer::SendUserMessage(IRecipientFilter& filter, int message,
//     const google::protobuf::Message& msg)
//-----------------------------------------------------------------------------
static bool PreSendUserMessage(HookType_t eHookType, CHook* pHook)
{
	if (g_HooksDisabled)
		return false;

	int iIndex = pHook->GetArgument<int>(2);
	if (!IsUserMessageHooked(iIndex))
		return false;

	BEGIN_BOOST_PY()
		object recipients = GetHooksFunction("_on_send_user_message")(
			CPointer(pHook->GetArgument<uintptr_t>(1)), iIndex,
			CPointer(pHook->GetArgument<uintptr_t>(3)));

		pHook->SetArgument<uintptr_t>(1, ExtractAddress(recipients, true));
	END_BOOST_PY_NORET()
	return false;
}

void HookSendUserMessage(object oSendUserMessage)
{
	CFunction* pSendUserMessage = ExtractHookableFunction(oSendUserMessage);
	if (!pSendUserMessage->AddHook(HOOKTYPE_PRE, &PreSendUserMessage))
		BOOST_RAISE_EXCEPTION(PyExc_RuntimeError, "Failed to hook SendUserMessage.");
}

#else
//-----------------------------------------------------------------------------
// bf_write* IVEngineServer::UserMessageBegin(IRecipientFilter* filter, int msg_type[,
//     const char* pszName])
//-----------------------------------------------------------------------------
static bool HandleUserMessageBegin(HookType_t eHookType, CHook* pHook)
{
	if (eHookType == HOOKTYPE_POST)
	{
		if (s_bHookedMessage)
		{
			s_ulHookedMessageBuffer = pHook->GetReturnValue<uintptr_t>();
			if (!s_ulHookedMessageBuffer)
				s_bHookedMessage = false;
		}
		return false;
	}

	s_bHookedMessage = false;
	if (g_HooksDisabled)
		return false;

	int iIndex = pHook->GetArgument<int>(2);
	if (!IsUserMessageHooked(iIndex))
		return false;

	BEGIN_BOOST_PY()
		object recipients = GetHooksFunction("_on_user_message_begin")(
			CPointer(pHook->GetArgument<uintptr_t>(1)), iIndex);

		pHook->SetArgument<uintptr_t>(1, ExtractAddress(recipients, true));
		s_iHookedMessageIndex = iIndex;
		s_bHookedMessage = true;
	END_BOOST_PY_NORET()
	return false;
}

//-----------------------------------------------------------------------------
// void IVEngineServer::MessageEnd()
//-----------------------------------------------------------------------------
static bool PreMessageEnd(HookType_t eHookType, CHook* pHook)
{
	// Only the messages UserMessageBegin replaced the filter of: a listener registered while a
	// message is being written doesn't get that message.
	if (!s_bHookedMessage)
		return false;

	s_bHookedMessage = false;
	if (g_HooksDisabled)
		return false;

	BEGIN_BOOST_PY()
		GetHooksFunction("_on_message_end")(
			s_iHookedMessageIndex, CPointer(s_ulHookedMessageBuffer));
	END_BOOST_PY_NORET()
	return false;
}

void HookUserMessageBegin(object oUserMessageBegin, object oMessageEnd)
{
	CFunction* pUserMessageBegin = ExtractHookableFunction(oUserMessageBegin);
	CFunction* pMessageEnd = ExtractHookableFunction(oMessageEnd);

	// A handler is only added once, so hooking again changes nothing.
	if (!pUserMessageBegin->AddHook(HOOKTYPE_PRE, &HandleUserMessageBegin) ||
		!pUserMessageBegin->AddHook(HOOKTYPE_POST, &HandleUserMessageBegin) ||
		!pMessageEnd->AddHook(HOOKTYPE_PRE, &PreMessageEnd))
		BOOST_RAISE_EXCEPTION(PyExc_RuntimeError, "Failed to hook UserMessageBegin or MessageEnd.");
}
#endif
