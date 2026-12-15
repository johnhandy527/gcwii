// SPDX-License-Identifier: GPL-2.0-or-later

#import <UIKit/UIKit.h>

@class GameFilePtrWrapper;

@interface RiivolutionViewController : UITableViewController

- (instancetype)initWithGame:(GameFilePtrWrapper*)game onSave:(void (^)(void))onSave;

@end
