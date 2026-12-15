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

#ifndef _MESSAGES_HOOKS_H
#define _MESSAGES_HOOKS_H

//-----------------------------------------------------------------------------
// Includes.
//-----------------------------------------------------------------------------
#include "boost/python.hpp"
using namespace boost::python;


//-----------------------------------------------------------------------------
// User message hooks.
//
// The engine functions that start and send user messages are hooked natively. The hooks only
// call messages.hooks for the message types some listener is registered for, so other
// messages don't run any Python.
//-----------------------------------------------------------------------------
// Count a listener manager of the message type that has listeners.
void AddUserMessageHook(int iIndex);

// Uncount a listener manager of the message type that has no listeners any more.
void RemoveUserMessageHook(int iIndex);

// The number of listener managers of the message type that have listeners.
int GetUserMessageHookCount(int iIndex);

#ifdef USE_PROTOBUF
// Hook IVEngineServer::SendUserMessage (a Function).
void HookSendUserMessage(object oSendUserMessage);
#else
// Hook IVEngineServer::UserMessageBegin and IVEngineServer::MessageEnd (Functions).
void HookUserMessageBegin(object oUserMessageBegin, object oMessageEnd);
#endif

#endif // _MESSAGES_HOOKS_H
