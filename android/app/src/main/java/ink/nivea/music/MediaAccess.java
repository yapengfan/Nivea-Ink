package ink.nivea.music;

import android.service.notification.NotificationListenerService;

/**
 * The component is used solely as the access grant for MediaSessionManager.
 * No notification callbacks, notification enumeration or notification forwarding.
 */
public final class MediaAccess extends NotificationListenerService {}
