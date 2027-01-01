// Type-check the declarations from check_file_collisions in test.sh.
export {};

type Assert<T extends true> = T;
type Equal<A, B> = (<T>() => T extends A ? 1 : 2) extends
  (<T>() => T extends B ? 1 : 2) ? true : false;
type Files = VueRiveFilesMeta;
type Font = Files['propsU1.riv']['fontAssets'][number];
type Image = Files['propsU2.riv']['imageAssets'][number];

type Checks = [
  Assert<Equal<Files['a-b.riv']['metaKey'], 'aB'>>,
  Assert<Equal<Files['a_b.riv']['metaKey'], 'aBU1'>>,
  Assert<Equal<Files['a_bU1.riv']['metaKey'], 'aBU2'>>,
  Assert<Equal<Files['rating.riv']['metaKey'], 'rating'>>,
  Assert<Equal<Files['ratingU1.riv']['metaKey'], 'ratingU1'>>,
  Assert<Equal<Files['ratingU1U1.riv']['metaKey'], 'ratingu1'>>,
  Assert<Equal<Files['a-b.riv']['enums']['Pet'], ABRiveFile.PetU1>>,
  Assert<Equal<Files['a_b.riv']['enums']['Pet'], ABU1RiveFile.PetU1>>,
  Assert<Equal<ABU1RiveFile.Person['my_pet'], VueRive.ViewModel<ABU1RiveFile.Pet>>>,
  Assert<Equal<ABU2RiveFile.Forest['roots'], VueRive.List<ABU2RiveFile.Node>>>,
  Assert<Equal<PropsU1RiveFile.ViewModel1['fontProperty'], Font | null>>,
  Assert<Equal<PropsU2RiveFile.Main['main_im'], Image | null>>,
  Assert<Equal<VueRiveStringField<'a_b.riv', 'Pet'>, 'name'>>,
  Assert<Equal<VueRiveStringField<'ratingU1.riv', 'Button'>, 'Item_Text' | 'State_1'>>,
  Assert<Equal<VueRiveExternalFont<'ratingU1U1.riv'>, 'Inter'>>,
  Assert<Equal<VueRiveExternalImage<'ratingU1U1.riv'>, 'custom_image'>>,
];

// @ts-expect-error Only the second rating.riv contains Button.
type WrongFile = VueRiveStringField<'rating.riv', 'Button'>;
