#pragma once

/**
 * Returns true if the currently running process is part of the Wii U system
 * shell (Wii U Menu, System Settings, Parental Controls, User/Account Settings,
 * Daily Log, Notifications, Electronic Manual, Data Transfer, System Applets,
 * or genuine Mii Maker / Health & Safety — excluding Aroma .wuhb homebrew apps
 * that borrow Mii Maker's or Health & Safety's Title ID).
 */
bool IsWiiUShellTitle();
