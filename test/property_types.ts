// Type-check with samples and the four data-binding fixtures from test.sh.
export {};

type Assert<T extends true> = T;
type Equal<A, B> = (<T>() => T extends A ? 1 : 2) extends
  (<T>() => T extends B ? 1 : 2) ? true : false;
type Font = VueRiveFilesMeta['data_bind_font_test.riv']['fontAssets'][number];
type Image = VueRiveFilesMeta['data_binding_images_test.riv']['imageAssets'][number];
type PetText = VueRiveStringField<'db_generator.riv', 'Pet'>;

type Checks = [
  Assert<Equal<PetText, 'name'>>,
  Assert<Equal<DataBindFontTestRiveFile.ViewModel1['fontProperty'], Font | null>>,
  Assert<Equal<DataBindFontTestRiveFile.ViewModel1['fontSource'], Font | null>>,
  Assert<Equal<DataBindingImagesTestRiveFile.Main['main_im'], Image | null>>,
  Assert<Equal<DataBindBlobTestRiveFile.Main['xml'], unknown>>,
  Assert<Equal<DataBindingArtboardsTestRiveFile.Main['ab'], unknown>>,
  Assert<Equal<DataBindingArtboardsTestRiveFile.Recursive['ab'], unknown>>,
];

// @ts-expect-error Rive enums are distinct from string properties.
const badField: PetText = 'pet_type';
