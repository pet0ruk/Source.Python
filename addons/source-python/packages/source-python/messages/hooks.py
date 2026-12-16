# ../messages/hooks.py

"""Provides user message hooking functionality."""

# TODO:
# - Implement more user messages
# - Use these message implementations for the UserMessageCreator subclasses.

# =============================================================================
# >> IMPORTS
# =============================================================================
# Source.Python
#   Core
from core import AutoUnload
#   Engines
from engines.server import engine_server
#   Filters
from filters.recipients import BaseRecipientFilter
from filters.recipients import RecipientFilter
#   Bitbuffers
from bitbuffers import BitBufferWrite
from bitbuffers import BitBufferRead
#   Listeners
from listeners import ListenerManager
#   Memory
from memory import make_object
from memory import get_virtual_function
#   Messages
from messages import UserMessage
from messages import get_message_index
from messages import get_message_name
from messages.impl import get_user_message_impl

from _messages import add_user_message_hook
from _messages import remove_user_message_hook

if UserMessage.is_protobuf():
    from _messages import ProtobufMessage
    from _messages import hook_send_user_message
else:
    from _messages import hook_user_message_begin


# =============================================================================
# >> ALL DECLARATION
# =============================================================================
__all__ = (
    'HookUserMessageBase',
    'HookBitBufferUserMessage',
    'HookProtobufUserMessage',
    'HookUserMessage',
)


# =============================================================================
# >> GLOBAL VARIABLES
# =============================================================================
_recipients = RecipientFilter()


# =============================================================================
# >> CLASSES
# =============================================================================
class _UserMessageListenerManager(ListenerManager):
    """The listeners of a hook type for a user message type.

    While it has listeners, the native user message hooks pass the messages
    of that type to this module; the other messages don't run any Python.
    """

    def __init__(self, message_index):
        """Create the listener manager of a user message type."""
        super().__init__()
        self.message_index = message_index

    def initialize(self):
        """Called before the first listener is registered."""
        _hook_user_messages()
        add_user_message_hook(self.message_index)

    def finalize(self):
        """Called after the last listener was unregistered."""
        remove_user_message_hook(self.message_index)


class _UserMessageHooks(dict):
    """The listener managers of a hook type, by user message index."""

    def __missing__(self, message_index):
        """Create the listener manager of a user message type."""
        manager = self[message_index] = _UserMessageListenerManager(
            message_index)
        return manager


class HookUserMessageBase(AutoUnload):
    """Base decorator for user message hooks."""

    def __init__(self, user_message):
        """Create a new user message hook.

        :param int/str user_message:
            The user message index or name to hook.
        :raise TypeError:
            Raised if ``user_message`` is not and int or str.
        :raise ValueError:
            Raised if the user message does not exist.
        """
        if isinstance(user_message, int):
            index = user_message
        elif isinstance(user_message, str):
            index = get_message_index(user_message)
        else:
            raise TypeError(
                'Invalid type for "user_message". int or str required.')

        self.message_index = index
        self.message_name = get_message_name(index)
        self.callback = None

        # Verify that it's a valid index
        if self.message_name is None:
            raise ValueError(f'Invalid user message: {user_message}')

    def __call__(self, callback):
        """Finalize the hook registration by registering the callback.

        :param object callback:
            A callable object that will be called when a user message is
            created.
        :return:
            The callback that has been passed.
        """
        if not callable(callback):
            raise ValueError('Callback must be callable.')

        # Registering the first listener of a message type hooks the engine
        # functions, which can raise
        self.hooks[self.message_index].register_listener(callback)
        self.callback = callback
        return self.callback

    def _unload_instance(self):
        """Unregister the user message hook."""
        if self.callback is None:
            return

        self.hooks[self.message_index].unregister_listener(self.callback)

    @property
    def hooks(self):
        """Return all hooks for a user message.

        :rtype: ListenerManager
        """
        raise NotImplementedError('Must be implemented by a subclass.')


class HookBitBufferUserMessage(HookUserMessageBase):
    """Decorator to register a raw user message hook for bitbuffer messages."""

    hooks = _UserMessageHooks()


class HookProtobufUserMessage(HookUserMessageBase):
    """Decorator to register a raw user message hook for protobuf messages."""

    hooks = _UserMessageHooks()


class HookUserMessage(HookUserMessageBase):
    """Decorator to register a convenient user message hook."""

    hooks = _UserMessageHooks()

    def __init__(self, user_message):
        """Create a new user message hook.

        :raise NotImplementedError:
            Raised if the user message has not been implemented yet in
            Source.Python.

        .. seealso:: :meth:`HookUserMessageBase.__init__`
        """
        super().__init__(user_message)

        # Verify that the user message is supported/implemented. This will
        # raise a NotImplementedError if it isn't.
        self.impl = get_user_message_impl(self.message_index)


# =============================================================================
# >> HELPER FUNCTIONS
# =============================================================================
def _copy_recipients(pointer):
    """Make ``_recipients`` a copy of the recipient filter at ``pointer``.

    It gets the filter's players and its reliable and init message flags.
    """
    try:
        recipients = make_object(BaseRecipientFilter, pointer)
    except RuntimeError:
        # Patch for issue #314
        recipients = RecipientFilter.from_abstract_pointer(pointer)

    # Not update(), which adds every player when it is given none
    _recipients.remove_all_players()
    _recipients.merge(recipients)
    _recipients.reliable = recipients.is_reliable()
    _recipients.init_message = recipients.is_init_message()


def _hook_user_messages():
    """Hook the engine functions that start and send user messages.

    The hooks are native, and only call this module for the user message
    types a listener is registered for. Hooking again changes nothing.
    """
    if UserMessage.is_protobuf():
        hook_send_user_message(
            get_virtual_function(engine_server, 'SendUserMessage'))
    else:
        hook_user_message_begin(
            get_virtual_function(engine_server, 'UserMessageBegin'),
            get_virtual_function(engine_server, 'MessageEnd'))


# =============================================================================
# >> CALLBACKS
# =============================================================================
# Called by the native hooks, only for hooked user message types.
def _on_send_user_message(recipients_pointer, message_index, buffer_pointer):
    """Handle a protobuf user message: IVEngineServer::SendUserMessage.

    :return: The recipient filter to send the message to.
    :rtype: RecipientFilter
    """
    user_message_hooks = HookUserMessage.hooks[message_index]
    protobuf_user_message_hooks = HookProtobufUserMessage.hooks[
        message_index]

    # Replace original recipients filter
    _copy_recipients(recipients_pointer)

    try:
        buffer = make_object(ProtobufMessage, buffer_pointer)
        wrapped_from_abstract = False
    except RuntimeError:
        # Patch for issue #390 - UserMessage was created by another plugin.
        buffer = ProtobufMessage.from_abstract_pointer(buffer_pointer)
        wrapped_from_abstract = True

    protobuf_user_message_hooks.notify(_recipients, buffer)

    # No need to do anything behind this if no listener is registered
    if user_message_hooks:
        try:
            impl = get_user_message_impl(message_index)
        except NotImplementedError:
            impl = None

        if impl is not None:
            data = impl.read(buffer)
            user_message_hooks.notify(_recipients, data)

            # Update buffer if data has been changed
            if data.has_been_changed():
                buffer.clear()
                impl.write(buffer, data)

    # If we wrapped the buffer from an abstract pointer, make sure to
    #   apply any changes that may have been made back into the original.
    if wrapped_from_abstract:
        buffer.parse_to_abstract_pointer(buffer_pointer)

    return _recipients


def _on_user_message_begin(recipients_pointer, message_index):
    """Start a bitbuffer user message: IVEngineServer::UserMessageBegin.

    :return: The recipient filter to send the message to.
    :rtype: RecipientFilter
    """
    # Replace original recipients filter
    _copy_recipients(recipients_pointer)
    return _recipients


def _on_message_end(message_index, buffer_write_pointer):
    """Handle a bitbuffer user message: IVEngineServer::MessageEnd."""
    # Retrieve the ListenerManager instances
    user_message_hooks = HookUserMessage.hooks[message_index]
    bitbuffer_user_message_hooks = HookBitBufferUserMessage.hooks[
        message_index]

    buffer_write = make_object(BitBufferWrite, buffer_write_pointer)
    buffer_read = BitBufferRead(buffer_write, False)

    org_current_bit = buffer_write.current_bit

    # For bitbuffers we need to make sure every callback starts reading and
    # writing from the very first bit.
    for callback in bitbuffer_user_message_hooks:
        buffer_read.seek_to_bit(0)
        buffer_write.seek_to_bit(0)
        callback(_recipients, buffer_read, buffer_write)

    # If none of the above callbacks wrote to the buffer, we need to restore
    # the current_bit to the original value.
    if buffer_write.current_bit == 0:
        buffer_write.seek_to_bit(org_current_bit)

    # No need to do anything behind this if no listener is registered
    if not user_message_hooks:
        return

    try:
        impl = get_user_message_impl(message_index)
    except NotImplementedError:
        return

    buffer_read.seek_to_bit(0)
    data = impl.read(buffer_read)
    user_message_hooks.notify(_recipients, data)

    # Update buffer if data has been changed
    if data.has_been_changed():
        buffer_write.seek_to_bit(0)
        impl.write(buffer_write, data)
