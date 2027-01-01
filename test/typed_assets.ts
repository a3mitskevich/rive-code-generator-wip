// Type-check with the declarations from the README's typed assets example.
export {};

type Assert<T extends true> = T;
type Equal<A, B> = [A, B] extends [B, A] ? true : false;
type Assets = 'file_assets.riv';
type Text = 'text_runs.riv';

type Checks = [
  Assert<Equal<VueRiveExternalFont<Assets>, 'Inter'>>,
  Assert<Equal<VueRiveExternalImage<Assets>, 'custom_image'>>,
  Assert<Equal<VueRiveFilesMeta[Assets]['assets']['customImage']['width'], 800>>,
  Assert<Equal<VueRiveFilesMeta[Assets]['externalImageAssets'][0]['assetId'], '2472778'>>,
  Assert<Equal<VueRiveFilesMeta[Text]['fontAssets'][0]['isEmbedded'], true>>,
  Assert<Equal<VueRiveExternalFont<Text>, never>>,
  Assert<Equal<VueRiveExternalImage<Text>, never>>,
  Assert<Equal<VueRiveStringField<'rewards.riv', 'Button'>, 'Item_Text' | 'State_1'>>,
  Assert<Equal<VueRiveStringField<'rewards.riv', 'Energy_Bar'>, never>>,
];

// @ts-expect-error An external image cannot be used as a font.
const badFont: VueRiveExternalFont<Assets> = 'custom_image';
// @ts-expect-error The model belongs to rewards.riv.
type BadModel = VueRiveStringField<Assets, 'Button'>;
