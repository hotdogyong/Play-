#import <UIKit/UIKit.h>

//List of the cards that can be used with Animal Kaiser games, for people that don't have them at hand
@interface CardListViewController : UIViewController

@property(nonatomic, copy) void (^barcodeHandler)(NSString*);

@end
