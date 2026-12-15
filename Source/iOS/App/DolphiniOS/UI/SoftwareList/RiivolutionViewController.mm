// SPDX-License-Identifier: GPL-2.0-or-later

#import "RiivolutionViewController.h"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#import "Common/FileSearch.h"
#import "Common/FileUtil.h"
#import "Common/StringUtil.h"
#import "DiscIO/GameModDescriptor.h"
#import "DiscIO/RiivolutionParser.h"
#import "UICommon/GameFile.h"

#import "FoundationStringUtil.h"
#import "GameFilePtrWrapper.h"
#import "LocalizationUtil.h"
#import "Swift.h"

namespace {
NSString* const kCellIdentifier = @"RiivolutionOption";

std::string RelativePath(const std::string& path, const std::string& directory) {
  const auto relative = StringToPath(path).lexically_relative(StringToPath(directory));
  return relative.empty() ? path : PathToString(relative);
}
}  // namespace

@implementation RiivolutionViewController {
  GameFilePtrWrapper* _game;
  void (^_onSave)(void);
  std::string _root;
  std::vector<DiscIO::Riivolution::Disc> _patches;
  std::optional<size_t> _selectedPatch;
}

- (instancetype)initWithGame:(GameFilePtrWrapper*)game onSave:(void (^)(void))onSave {
  if (self = [super initWithStyle:UITableViewStyleInsetGrouped]) {
    _game = game;
    _onSave = [onSave copy];
  }
  return self;
}

- (void)viewDidLoad {
  [super viewDidLoad];
  self.title = @"Riivolution";
  [self.tableView registerClass:UITableViewCell.class forCellReuseIdentifier:kCellIdentifier];

  _root = File::GetUserPath(D_RIIVOLUTION_IDX);
  const auto& game = *_game.gameFile;
  const auto& gameID = game.GetGameID();
  auto xmlPaths = Common::DoFileSearch({_root + "riivolution"}, {".xml"});
  std::sort(xmlPaths.begin(), xmlPaths.end());
  const auto defaults = (gameID.size() == 4 || gameID.size() == 6) ?
      DiscIO::Riivolution::ParseConfigFile(_root + "riivolution/config/" + gameID.substr(0, 4) + ".xml") :
      std::nullopt;
  for (const auto& path : xmlPaths) {
    auto patch = DiscIO::Riivolution::ParseFile(path);
    if (!patch || !patch->IsValidForGame(gameID, game.GetRevision(), game.GetDiscNumber())) {
      continue;
    }
    if (defaults) {
      DiscIO::Riivolution::ApplyConfigDefaults(&*patch, *defaults);
    }
    _patches.push_back(std::move(*patch));
  }
  [self showPatchList];
}

- (void)showPatchList {
  _selectedPatch.reset();
  self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc]
      initWithBarButtonSystemItem:UIBarButtonSystemItemClose target:self action:@selector(close)];
  self.navigationItem.rightBarButtonItem = nil;
  [self.tableView reloadData];
}

- (void)close {
  [self dismissViewControllerAnimated:true completion:nil];
}

- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView {
  return _selectedPatch ? _patches[*_selectedPatch].m_sections.size() : 1;
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section {
  return _selectedPatch ? _patches[*_selectedPatch].m_sections[section].m_options.size() :
                          _patches.size();
}

- (NSString*)tableView:(UITableView*)tableView titleForHeaderInSection:(NSInteger)section {
  return _selectedPatch ? CppToFoundationString(_patches[*_selectedPatch].m_sections[section].m_name) :
                          @"Patch XML";
}

- (NSString*)tableView:(UITableView*)tableView titleForFooterInSection:(NSInteger)section {
  if (_selectedPatch || !_patches.empty()) {
    return nil;
  }
  return @"No patches match this disc. In Files, copy the mod’s riivolution folder and its "
         @"companion files to GCWii → Load → Riivolution. Then reopen this screen.";
}

- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)indexPath {
  UITableViewCell* cell = [tableView dequeueReusableCellWithIdentifier:kCellIdentifier
                                                         forIndexPath:indexPath];
  UIListContentConfiguration* content = [cell defaultContentConfiguration];
  cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
  if (_selectedPatch) {
    const auto& option = _patches[*_selectedPatch].m_sections[indexPath.section].m_options[indexPath.row];
    content.text = CppToFoundationString(option.m_name);
    content.secondaryText = option.m_selected_choice > 0 &&
                                    option.m_selected_choice <= option.m_choices.size() ?
                                CppToFoundationString(option.m_choices[option.m_selected_choice - 1].m_name) :
                                DOLCoreLocalizedString(@"Disabled");
  } else {
    content.text = CppToFoundationString(_patches[indexPath.row].m_xml_path).lastPathComponent;
  }
  cell.contentConfiguration = content;
  return cell;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath {
  [tableView deselectRowAtIndexPath:indexPath animated:true];
  if (!_selectedPatch) {
    _selectedPatch = indexPath.row;
    self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc]
        initWithTitle:@"Patches" style:UIBarButtonItemStylePlain target:self action:@selector(showPatchList)];
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc]
        initWithTitle:@"Save Preset" style:UIBarButtonItemStyleDone target:self action:@selector(promptToSave)];
    [tableView reloadData];
    return;
  }

  const size_t patchIndex = *_selectedPatch;
  const auto& option = _patches[patchIndex].m_sections[indexPath.section].m_options[indexPath.row];
  UIAlertController* picker = [UIAlertController alertControllerWithTitle:CppToFoundationString(option.m_name)
      message:nil preferredStyle:UIAlertControllerStyleActionSheet];
  for (size_t choice = 0; choice <= option.m_choices.size(); ++choice) {
    NSString* name = choice == 0 ? DOLCoreLocalizedString(@"Disabled") :
                                 CppToFoundationString(option.m_choices[choice - 1].m_name);
    [picker addAction:[UIAlertAction actionWithTitle:name style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
      self->_patches[patchIndex].m_sections[indexPath.section].m_options[indexPath.row].m_selected_choice =
          static_cast<u32>(choice);
      [tableView reloadRowsAtIndexPaths:@[indexPath] withRowAnimation:UITableViewRowAnimationNone];
    }]];
  }
  [picker addAction:[UIAlertAction actionWithTitle:DOLCoreLocalizedString(@"Cancel")
      style:UIAlertActionStyleCancel handler:nil]];
  picker.popoverPresentationController.sourceView = tableView;
  picker.popoverPresentationController.sourceRect = [tableView rectForRowAtIndexPath:indexPath];
  [self presentViewController:picker animated:true completion:nil];
}

- (void)showError:(NSString*)message {
  UIAlertController* alert = [UIAlertController alertControllerWithTitle:DOLCoreLocalizedString(@"Error")
      message:message preferredStyle:UIAlertControllerStyleAlert];
  [alert addAction:[UIAlertAction actionWithTitle:DOLCoreLocalizedString(@"OK")
      style:UIAlertActionStyleDefault handler:nil]];
  [self presentViewController:alert animated:true completion:nil];
}

- (void)promptToSave {
  const auto& patch = _patches[*_selectedPatch];
  if (patch.GeneratePatches(_game.gameFile->GetGameID()).empty()) {
    [self showError:@"Select at least one option that applies a patch."];
    return;
  }

  NSString* defaultName = CppToFoundationString(patch.m_xml_path).lastPathComponent.stringByDeletingPathExtension;
  UIAlertController* dialog = [UIAlertController alertControllerWithTitle:@"Save Riivolution Preset"
      message:@"The preset will appear as a separate game in your library." preferredStyle:UIAlertControllerStyleAlert];
  [dialog addTextFieldWithConfigurationHandler:^(UITextField* field) {
    field.text = defaultName;
  }];
  [dialog addAction:[UIAlertAction actionWithTitle:DOLCoreLocalizedString(@"Cancel")
      style:UIAlertActionStyleCancel handler:nil]];
  __weak UIAlertController* weakDialog = dialog;
  [dialog addAction:[UIAlertAction actionWithTitle:@"Save" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
    NSString* name = [weakDialog.textFields.firstObject.text
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    [self savePresetWithName:name.length ? name : defaultName];
  }]];
  [self presentViewController:dialog animated:true completion:nil];
}

- (void)savePresetWithName:(NSString*)name {
  const auto& disc = _patches[*_selectedPatch];
  NSString* directory = [UserFolderUtil getSoftwareFolder];
  const std::string softwarePath = FoundationToCppString(directory);
  DiscIO::GameModDescriptor descriptor;
  descriptor.base_file = RelativePath(_game.gameFile->GetFilePath(), softwarePath);
  descriptor.display_name = FoundationToCppString(name);
  auto& patch = descriptor.riivolution.emplace().patches.emplace_back();
  patch.xml = RelativePath(disc.m_xml_path, softwarePath);
  patch.root = RelativePath(_root, softwarePath);

  // Preserve desktop Dolphin's option order and keys for NetPlay's game identifier.
  for (const auto& section : disc.m_sections) {
    for (const auto& option : section.m_options) {
      auto& entry = patch.options.emplace_back();
      entry.section_name = section.m_name;
      entry.option_id = option.m_id;
      if (option.m_id.empty()) {
        entry.option_name = option.m_name;
      }
      entry.choice = option.m_selected_choice;
    }
  }

  NSString* filename = [NSString stringWithFormat:@"Riivolution-%@.json", NSUUID.UUID.UUIDString];
  NSString* path = [directory stringByAppendingPathComponent:filename];
  const auto json = DiscIO::WriteGameModDescriptorString(descriptor, true);
  NSData* data = [NSData dataWithBytes:json.data() length:json.size()];
  NSError* error = nil;
  if (![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
    [self showError:error.localizedDescription];
    return;
  }
  [self dismissViewControllerAnimated:true completion:_onSave];
}

@end
