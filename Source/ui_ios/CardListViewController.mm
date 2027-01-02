#import "CardListViewController.h"

//Cards come from the same file as the web version. Every card has these:
//c: barcode, n: number, e: English name, z: Chinese name, t: type, r: rarity, v: versions, a: attack, h: health
//They're already sorted from the rarest to the most common ones.

static NSString* const STARRED_CARDS_KEY = @"StarredCards";
static NSString* const CARD_ORDER_KEY = @"CardOrder";
static NSString* const CELL_IDENTIFIER = @"Card";

static NSArray<NSArray<NSString*>*>* GetCardTypes()
{
	return @[ @[ @"starred", @"收藏" ], @[ @"", @"全部" ], @[ @"A", @"動物" ], @[ @"S", @"強化" ], @[ @"M", @"奇蹟" ] ];
}

static NSArray<NSArray<NSString*>*>* GetCardRarities()
{
	return @[
		@[ @"", @"全部稀有度" ], @[ @"U", @"究極卡" ], @[ @"K", @"帝王卡" ], @[ @"G", @"金卡" ],
		@[ @"S", @"銀卡" ], @[ @"B", @"銅卡" ], @[ @"N", @"普卡" ], @[ @"P", @"贈品卡" ]
	];
}

static NSArray<NSArray<NSString*>*>* GetCardVersions()
{
	NSMutableArray* versions = [NSMutableArray arrayWithObject:@[ @"", @"全部版本" ]];
	for(int i = 8; i >= 1; i--)
	{
		[versions addObject:@[ [NSString stringWithFormat:@"E%d", i], [NSString stringWithFormat:@"Evolution %d", i] ]];
	}
	for(int i = 6; i >= 1; i--)
	{
		[versions addObject:@[ [NSString stringWithFormat:@"V%d", i], [NSString stringWithFormat:@"第 %d 彈", i] ]];
	}
	[versions addObject:@[ @"P", @"贈品卡" ]];
	return versions;
}

static NSArray<NSArray<NSString*>*>* GetCardOrders()
{
	return @[ @[ @"", @"稀有度高到低" ], @[ @"a", @"攻擊力高到低" ], @[ @"h", @"體力高到低" ], @[ @"n", @"照卡號" ] ];
}

static NSString* GetOptionName(NSArray<NSArray<NSString*>*>* options, NSString* value)
{
	for(NSArray<NSString*>* option in options)
	{
		if([option[0] isEqualToString:value]) return option[1];
	}
	return options[0][1];
}

@interface CardListViewController () <UITableViewDataSource, UITableViewDelegate, UISearchBarDelegate>
@property(nonatomic, copy) NSArray<NSDictionary*>* cards;
@property(nonatomic, copy) NSArray<NSDictionary*>* visibleCards;
@property(nonatomic, strong) NSMutableSet<NSString*>* starredCards;
@property(nonatomic, copy) NSString* version;
@property(nonatomic, copy) NSString* rarity;
@property(nonatomic, copy) NSString* order;
@property(nonatomic, strong) UISegmentedControl* typeControl;
@property(nonatomic, strong) UISearchBar* searchBar;
@property(nonatomic, strong) UIButton* versionButton;
@property(nonatomic, strong) UIButton* rarityButton;
@property(nonatomic, strong) UIButton* orderButton;
@property(nonatomic, strong) UILabel* statusLabel;
@property(nonatomic, strong) UITableView* tableView;
@end

@implementation CardListViewController

- (void)viewDidLoad
{
	[super viewDidLoad];

	self.view.backgroundColor = [UIColor whiteColor];
	if(@available(iOS 13.0, *))
	{
		self.view.backgroundColor = [UIColor systemBackgroundColor];
	}
	self.view.layer.cornerRadius = 12;
	self.view.clipsToBounds = YES;

	auto defaults = [NSUserDefaults standardUserDefaults];
	self.starredCards = [NSMutableSet setWithArray:[defaults stringArrayForKey:STARRED_CARDS_KEY] ?: @[]];
	self.version = @"";
	self.rarity = @"";
	self.order = [defaults stringForKey:CARD_ORDER_KEY] ?: @"";

	NSMutableArray<NSString*>* typeNames = [NSMutableArray array];
	for(NSArray<NSString*>* type in GetCardTypes())
	{
		[typeNames addObject:type[1]];
	}
	self.typeControl = [[UISegmentedControl alloc] initWithItems:typeNames];
	self.typeControl.selectedSegmentIndex = (self.starredCards.count != 0) ? 0 : 1;
	[self.typeControl addTarget:self action:@selector(filterCards) forControlEvents:UIControlEventValueChanged];

	self.searchBar = [[UISearchBar alloc] init];
	self.searchBar.placeholder = @"卡名或卡號";
	self.searchBar.searchBarStyle = UISearchBarStyleMinimal;
	self.searchBar.autocorrectionType = UITextAutocorrectionTypeNo;
	self.searchBar.autocapitalizationType = UITextAutocapitalizationTypeNone;
	self.searchBar.delegate = self;

	self.versionButton = [self createFilterButton:@selector(onVersionButtonClick)];
	self.rarityButton = [self createFilterButton:@selector(onRarityButtonClick)];
	self.orderButton = [self createFilterButton:@selector(onOrderButtonClick)];
	auto filterStack = [[UIStackView alloc] initWithArrangedSubviews:@[ self.versionButton, self.rarityButton, self.orderButton ]];
	filterStack.distribution = UIStackViewDistributionFillEqually;

	self.statusLabel = [[UILabel alloc] init];
	self.statusLabel.font = [UIFont systemFontOfSize:13];
	self.statusLabel.textAlignment = NSTextAlignmentCenter;
	self.statusLabel.numberOfLines = 0;

	self.tableView = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
	self.tableView.dataSource = self;
	self.tableView.delegate = self;
	self.tableView.keyboardDismissMode = UIScrollViewKeyboardDismissModeOnDrag;

	auto stack = [[UIStackView alloc] initWithArrangedSubviews:@[ self.typeControl, self.searchBar, filterStack, self.statusLabel, self.tableView ]];
	stack.axis = UILayoutConstraintAxisVertical;
	stack.spacing = 4;
	stack.translatesAutoresizingMaskIntoConstraints = NO;
	[self.view addSubview:stack];
	[NSLayoutConstraint activateConstraints:@[
		[stack.topAnchor constraintEqualToAnchor:self.view.topAnchor constant:8],
		[stack.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor constant:8],
		[stack.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:-8],
		[stack.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor],
	]];

	auto path = [[NSBundle mainBundle] pathForResource:@"cards" ofType:@"json"];
	auto data = path ? [NSData dataWithContentsOfFile:path] : nil;
	id cards = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
	self.cards = [cards isKindOfClass:[NSArray class]] ? cards : @[];
	[self filterCards];
}

- (UIButton*)createFilterButton:(SEL)action
{
	auto button = [UIButton buttonWithType:UIButtonTypeSystem];
	button.titleLabel.font = [UIFont systemFontOfSize:14];
	button.titleLabel.adjustsFontSizeToFitWidth = YES;
	[button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
	return button;
}

- (void)showOptions:(NSArray<NSArray<NSString*>*>*)options fromButton:(UIButton*)button handler:(void (^)(NSString*))handler
{
	auto alert = [UIAlertController alertControllerWithTitle:nil message:nil preferredStyle:UIAlertControllerStyleActionSheet];
	for(NSArray<NSString*>* option in options)
	{
		NSString* value = option[0];
		[alert addAction:[UIAlertAction actionWithTitle:option[1]
		                                          style:UIAlertActionStyleDefault
		                                        handler:^(UIAlertAction*) {
			                                      handler(value);
			                                      [self filterCards];
		                                        }]];
	}
	[alert addAction:[UIAlertAction actionWithTitle:@"取消" style:UIAlertActionStyleCancel handler:nil]];
	//Needed on iPad
	alert.popoverPresentationController.sourceView = button;
	alert.popoverPresentationController.sourceRect = button.bounds;
	[self presentViewController:alert animated:YES completion:nil];
}

- (void)onVersionButtonClick
{
	[self showOptions:GetCardVersions()
	       fromButton:self.versionButton
	          handler:^(NSString* value) {
		        self.version = value;
	          }];
}

- (void)onRarityButtonClick
{
	[self showOptions:GetCardRarities()
	       fromButton:self.rarityButton
	          handler:^(NSString* value) {
		        self.rarity = value;
	          }];
}

- (void)onOrderButtonClick
{
	[self showOptions:GetCardOrders()
	       fromButton:self.orderButton
	          handler:^(NSString* value) {
		        self.order = value;
		        [[NSUserDefaults standardUserDefaults] setObject:value forKey:CARD_ORDER_KEY];
	          }];
}

- (void)filterCards
{
	NSString* type = GetCardTypes()[self.typeControl.selectedSegmentIndex][0];
	NSMutableArray<NSString*>* words = [NSMutableArray array];
	for(NSString* word in [(self.searchBar.text ?: @"").lowercaseString componentsSeparatedByCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]])
	{
		if(word.length != 0) [words addObject:word];
	}

	NSMutableArray<NSDictionary*>* visibleCards = [NSMutableArray array];
	for(NSDictionary* card in self.cards)
	{
		if([type isEqualToString:@"starred"])
		{
			if(![self.starredCards containsObject:card[@"c"]]) continue;
		}
		else if((type.length != 0) && ![card[@"t"] isEqual:type])
		{
			continue;
		}
		if((self.version.length != 0) && ![card[@"v"] containsObject:self.version]) continue;
		if((self.rarity.length != 0) && ![card[@"r"] isEqual:self.rarity]) continue;

		NSString* number = card[@"n"] ?: @"";
		NSString* text = [NSString stringWithFormat:@"%@ %@ %@ %@", card[@"z"], card[@"e"], number,
		                                            [number stringByReplacingOccurrencesOfString:@"-" withString:@""]]
		                     .lowercaseString;
		bool matches = true;
		for(NSString* word in words)
		{
			if(![text containsString:word]) matches = false;
		}
		if(matches) [visibleCards addObject:card];
	}

	if([self.order isEqualToString:@"a"] || [self.order isEqualToString:@"h"])
	{
		NSString* key1 = self.order;
		NSString* key2 = [key1 isEqualToString:@"a"] ? @"h" : @"a";
		[visibleCards sortWithOptions:NSSortStable
		              usingComparator:^NSComparisonResult(NSDictionary* card1, NSDictionary* card2) {
			            for(NSString* key in @[ key1, key2 ])
			            {
				            NSInteger value1 = [card1[key] integerValue];
				            NSInteger value2 = [card2[key] integerValue];
				            if(value1 != value2) return (value1 > value2) ? NSOrderedAscending : NSOrderedDescending;
			            }
			            return NSOrderedSame;
		              }];
	}
	else if([self.order isEqualToString:@"n"])
	{
		[visibleCards sortWithOptions:NSSortStable
		              usingComparator:^NSComparisonResult(NSDictionary* card1, NSDictionary* card2) {
			            NSUInteger type1 = [@"ASM" rangeOfString:card1[@"t"]].location;
			            NSUInteger type2 = [@"ASM" rangeOfString:card2[@"t"]].location;
			            if(type1 != type2) return (type1 < type2) ? NSOrderedAscending : NSOrderedDescending;
			            NSString* number1 = card1[@"n"] ?: @"";
			            NSString* number2 = card2[@"n"] ?: @"";
			            //Cards without a number are at the end
			            if((number1.length == 0) != (number2.length == 0)) return (number1.length != 0) ? NSOrderedAscending : NSOrderedDescending;
			            return [number1 compare:number2 options:NSNumericSearch];
		              }];
	}

	self.visibleCards = visibleCards;
	[self.versionButton setTitle:GetOptionName(GetCardVersions(), self.version) forState:UIControlStateNormal];
	[self.rarityButton setTitle:GetOptionName(GetCardRarities(), self.rarity) forState:UIControlStateNormal];
	[self.orderButton setTitle:GetOptionName(GetCardOrders(), self.order) forState:UIControlStateNormal];
	if(visibleCards.count != 0)
	{
		self.statusLabel.text = [NSString stringWithFormat:@"%lu 張，遊戲要求刷卡時點一下就送出", static_cast<unsigned long>(visibleCards.count)];
	}
	else if([type isEqualToString:@"starred"])
	{
		self.statusLabel.text = @"還沒有收藏，點卡片右邊的 ☆ 就會加進來";
	}
	else
	{
		self.statusLabel.text = @"找不到符合的卡片";
	}
	[self.tableView reloadData];
	[self.tableView setContentOffset:CGPointZero animated:NO];
}

- (void)searchBar:(UISearchBar*)searchBar textDidChange:(NSString*)searchText
{
	[self filterCards];
}

- (void)searchBarSearchButtonClicked:(UISearchBar*)searchBar
{
	[searchBar resignFirstResponder];
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
	return self.visibleCards.count;
}

- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)indexPath
{
	auto cell = [tableView dequeueReusableCellWithIdentifier:CELL_IDENTIFIER];
	if(!cell)
	{
		cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:CELL_IDENTIFIER];
		cell.detailTextLabel.numberOfLines = 0;
		auto star = [UIButton buttonWithType:UIButtonTypeSystem];
		star.frame = CGRectMake(0, 0, 44, 44);
		star.titleLabel.font = [UIFont systemFontOfSize:24];
		[star addTarget:self action:@selector(onStarButtonClick:) forControlEvents:UIControlEventTouchUpInside];
		cell.accessoryView = star;
	}

	NSDictionary* card = self.visibleCards[indexPath.row];
	cell.textLabel.text = [NSString stringWithFormat:@"%@　%@", card[@"z"], GetOptionName(GetCardRarities(), card[@"r"])];
	NSMutableArray<NSString*>* details = [NSMutableArray array];
	if(card[@"a"]) [details addObject:[NSString stringWithFormat:@"攻擊 %@・體力 %@", card[@"a"], card[@"h"]]];
	for(NSString* key in @[ @"n", @"e" ])
	{
		NSString* value = card[key];
		if(value.length != 0) [details addObject:value];
	}
	cell.detailTextLabel.text = [details componentsJoinedByString:@"・"];
	[self updateStar:static_cast<UIButton*>(cell.accessoryView) forCard:card];
	return cell;
}

- (void)updateStar:(UIButton*)star forCard:(NSDictionary*)card
{
	bool starred = [self.starredCards containsObject:card[@"c"]];
	[star setTitle:(starred ? @"★" : @"☆") forState:UIControlStateNormal];
	star.accessibilityLabel = [NSString stringWithFormat:@"%@ %@", starred ? @"取消收藏" : @"收藏", card[@"z"]];
}

- (void)onStarButtonClick:(UIButton*)star
{
	auto position = [star convertPoint:CGPointMake(CGRectGetMidX(star.bounds), CGRectGetMidY(star.bounds)) toView:self.tableView];
	auto indexPath = [self.tableView indexPathForRowAtPoint:position];
	if(!indexPath) return;
	NSDictionary* card = self.visibleCards[indexPath.row];
	NSString* barcode = card[@"c"];
	if([self.starredCards containsObject:barcode])
	{
		[self.starredCards removeObject:barcode];
	}
	else
	{
		[self.starredCards addObject:barcode];
	}
	[[NSUserDefaults standardUserDefaults] setObject:self.starredCards.allObjects forKey:STARRED_CARDS_KEY];
	[self updateStar:star forCard:card];
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath
{
	[tableView deselectRowAtIndexPath:indexPath animated:YES];
	NSDictionary* card = self.visibleCards[indexPath.row];
	if(self.barcodeHandler)
	{
		self.barcodeHandler(card[@"c"]);
	}
	self.statusLabel.text = [NSString stringWithFormat:@"已刷卡：%@", card[@"z"]];
}

@end
