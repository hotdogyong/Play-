#import <UIKit/UIKit.h>

//Small camera preview that reports the barcodes of the cards used by some arcade games
@interface BarcodeScannerViewController : UIViewController

//Called on the main thread
@property(nonatomic, copy) void (^barcodeHandler)(NSString*);

@end
