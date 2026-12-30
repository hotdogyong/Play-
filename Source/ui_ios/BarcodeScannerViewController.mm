#import "BarcodeScannerViewController.h"
#import <AVFoundation/AVFoundation.h>

//Animal Kaiser cards have a Code 128 barcode that contains 8 characters
static const NSUInteger CARD_BARCODE_LENGTH = 8;

//The camera reports a barcode for as long as it's visible, but a card should only be scanned once.
//The same card can be scanned again after it has been out of sight for this amount of time.
static const NSTimeInterval CARD_REPEAT_DELAY = 1.0;

@interface BarcodeScannerViewController () <AVCaptureMetadataOutputObjectsDelegate>
@property(nonatomic, strong) AVCaptureSession* session;
@property(nonatomic, strong) AVCaptureMetadataOutput* metadataOutput;
@property(nonatomic, strong) AVCaptureVideoPreviewLayer* previewLayer;
@property(nonatomic, strong) dispatch_queue_t sessionQueue;
@property(nonatomic, strong) UILabel* statusLabel;
@property(nonatomic, strong) UINotificationFeedbackGenerator* feedbackGenerator;
@property(nonatomic, copy) NSString* lastBarcode;
@property(nonatomic) NSTimeInterval lastBarcodeTime;
@end

@implementation BarcodeScannerViewController

- (void)viewDidLoad
{
	[super viewDidLoad];

	self.view.backgroundColor = [UIColor blackColor];
	self.view.layer.cornerRadius = 12;
	self.view.clipsToBounds = YES;

	self.feedbackGenerator = [[UINotificationFeedbackGenerator alloc] init];
	self.sessionQueue = dispatch_queue_create("com.virtualapplications.play.barcodescanner", DISPATCH_QUEUE_SERIAL);
	self.session = [[AVCaptureSession alloc] init];
	//Audio is handled by the emulator
	self.session.automaticallyConfiguresApplicationAudioSession = NO;

	self.previewLayer = [AVCaptureVideoPreviewLayer layerWithSession:self.session];
	self.previewLayer.videoGravity = AVLayerVideoGravityResizeAspectFill;
	[self.view.layer addSublayer:self.previewLayer];

	self.statusLabel = [[UILabel alloc] init];
	self.statusLabel.textColor = [UIColor whiteColor];
	self.statusLabel.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6];
	self.statusLabel.textAlignment = NSTextAlignmentCenter;
	self.statusLabel.numberOfLines = 0;
	self.statusLabel.translatesAutoresizingMaskIntoConstraints = NO;
	[self.view addSubview:self.statusLabel];
	[NSLayoutConstraint activateConstraints:@[
		[self.statusLabel.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor],
		[self.statusLabel.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
		[self.statusLabel.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor],
		[self.statusLabel.heightAnchor constraintGreaterThanOrEqualToConstant:32],
	]];
}

- (void)viewDidAppear:(BOOL)animated
{
	[super viewDidAppear:animated];

	switch([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo])
	{
	case AVAuthorizationStatusAuthorized:
		[self startSession];
		break;
	case AVAuthorizationStatusNotDetermined:
	{
		__weak BarcodeScannerViewController* weakSelf = self;
		[AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
		                         completionHandler:^(BOOL granted) {
			                       dispatch_async(dispatch_get_main_queue(), ^{
				                     if(granted)
				                     {
					                     [weakSelf startSession];
				                     }
				                     else
				                     {
					                     [weakSelf showCameraDenied];
				                     }
			                       });
		                         }];
	}
	break;
	default:
		[self showCameraDenied];
		break;
	}
}

- (void)viewDidDisappear:(BOOL)animated
{
	[super viewDidDisappear:animated];

	auto session = self.session;
	dispatch_async(self.sessionQueue, ^{
	  [session stopRunning];
	});
}

- (void)viewDidLayoutSubviews
{
	[super viewDidLayoutSubviews];
	self.previewLayer.frame = self.view.bounds;
	[self updatePreviewOrientation];
}

- (void)showCameraDenied
{
	self.statusLabel.text = @"Camera access is disabled. Allow it for Play! in the Settings app.";
}

- (void)startSession
{
	//Scanner might have been closed while waiting for the permission
	if(!self.view.window) return;

	self.statusLabel.text = @"Point the camera at a card's barcode";

	__weak BarcodeScannerViewController* weakSelf = self;
	dispatch_async(self.sessionQueue, ^{
	  auto strongSelf = weakSelf;
	  if(!strongSelf) return;
	  bool succeeded = [strongSelf configureSession];
	  if(succeeded)
	  {
		  [strongSelf.session startRunning];
	  }
	  dispatch_async(dispatch_get_main_queue(), ^{
		if(succeeded)
		{
			[weakSelf updatePreviewOrientation];
		}
		else
		{
			weakSelf.statusLabel.text = @"Camera is not available.";
		}
	  });
	});
}

//Called on the session queue
- (bool)configureSession
{
	if(self.metadataOutput) return true;

	auto device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
	if(!device) return false;

	auto input = [AVCaptureDeviceInput deviceInputWithDevice:device error:nil];
	auto output = [[AVCaptureMetadataOutput alloc] init];
	if(!input || ![self.session canAddInput:input]) return false;

	[self.session beginConfiguration];
	if([self.session canSetSessionPreset:AVCaptureSessionPreset1920x1080])
	{
		self.session.sessionPreset = AVCaptureSessionPreset1920x1080;
	}
	[self.session addInput:input];
	bool succeeded = false;
	if([self.session canAddOutput:output])
	{
		[self.session addOutput:output];
		//Setting a type that's not available throws an exception
		if([output.availableMetadataObjectTypes containsObject:AVMetadataObjectTypeCode128Code])
		{
			output.metadataObjectTypes = @[ AVMetadataObjectTypeCode128Code ];
			[output setMetadataObjectsDelegate:self queue:dispatch_get_main_queue()];
			self.metadataOutput = output;
			succeeded = true;
		}
	}
	[self.session commitConfiguration];

	//Barcodes are small, cards need to be held close to the camera
	if(device.autoFocusRangeRestrictionSupported && [device lockForConfiguration:nil])
	{
		device.autoFocusRangeRestriction = AVCaptureAutoFocusRangeRestrictionNear;
		[device unlockForConfiguration];
	}

	return succeeded;
}

- (void)updatePreviewOrientation
{
//Replacement APIs are only available on iOS 17 and up
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
	auto connection = self.previewLayer.connection;
	if(!connection.supportsVideoOrientation) return;

	auto interfaceOrientation = UIInterfaceOrientationUnknown;
	if(@available(iOS 13.0, *))
	{
		interfaceOrientation = self.view.window.windowScene.interfaceOrientation;
	}
	else
	{
		interfaceOrientation = [UIApplication sharedApplication].statusBarOrientation;
	}

	//The emulator is only displayed in landscape
	connection.videoOrientation = (interfaceOrientation == UIInterfaceOrientationLandscapeLeft)
	                                  ? AVCaptureVideoOrientationLandscapeLeft
	                                  : AVCaptureVideoOrientationLandscapeRight;
#pragma clang diagnostic pop
}

- (void)captureOutput:(AVCaptureOutput*)output didOutputMetadataObjects:(NSArray<__kindof AVMetadataObject*>*)metadataObjects fromConnection:(AVCaptureConnection*)connection
{
	for(AVMetadataObject* metadataObject in metadataObjects)
	{
		if(![metadataObject isKindOfClass:[AVMetadataMachineReadableCodeObject class]]) continue;
		NSString* barcode = [(AVMetadataMachineReadableCodeObject*)metadataObject stringValue];
		if(barcode.length == 0) continue;
		[self processBarcode:barcode];
		break;
	}
}

- (void)processBarcode:(NSString*)barcode
{
	auto currentTime = [NSProcessInfo processInfo].systemUptime;
	bool isRepeat = [barcode isEqualToString:self.lastBarcode] &&
	                ((currentTime - self.lastBarcodeTime) < CARD_REPEAT_DELAY);
	self.lastBarcode = barcode;
	self.lastBarcodeTime = currentTime;
	if(isRepeat) return;

	bool isCard = (barcode.length == CARD_BARCODE_LENGTH) && [barcode canBeConvertedToEncoding:NSASCIIStringEncoding];
	if(!isCard)
	{
		self.statusLabel.text = [NSString stringWithFormat:@"Not a game card: %@", barcode];
		[self.feedbackGenerator notificationOccurred:UINotificationFeedbackTypeError];
		return;
	}

	self.statusLabel.text = [NSString stringWithFormat:@"Scanned: %@", barcode];
	[self.feedbackGenerator notificationOccurred:UINotificationFeedbackTypeSuccess];
	if(self.barcodeHandler)
	{
		self.barcodeHandler(barcode);
	}
}

@end
